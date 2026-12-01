/*
  ADXL345 (GY-291) on Beetle ESP32-C6 (I2C)

  Wiring:
    VCC -> 3V3, 
    GND -> GND, 
    SDA -> GPIO19, 
    SCL -> GPIO20,
    CS  -> 3V3, 
    SDO -> GND (address 0x53)

  Idea:
    Raw samples are NOT kept. The recording is cut into back-to-back blocks of FFT_SAMPLES samples
    (no overlap, no gaps). Every block is turned into a power spectrum, added to a running total,
    and then thrown away. At the end of the run the averaged spectrum is printed.
    Memory use therefore depends on FFT_SAMPLES, not on how long you record.

  Tasks (higher number = higher priority):
    samplingTask (4): empties the sensor FIFO every POLL_MS and fills the current block
    packetTask   (3): handles ESP-NOW packets that the receive callback put in a queue
    fftTask      (2): runs the FFT on a finished block (long job, may be interrupted by the other two)
    The Wi-Fi/ESP-NOW tasks of the system run at an even higher priority and are not affected by these.

  Only samplingTask (and setup(), before the tasks start) may use Wire.
*/

#include <Wire.h>
#include <WiFi.h>
#include <esp_now.h>
#include <arduinoFFT.h>

// SETTINGS
#define RECORD_SECONDS        60      // How long one run lasts. Rounded to whole FFT blocks. (Since FFT only works on sample sizes to the power of two)
#define AUTO_RESTART          0       // 0 = record once, then idle (ESP-NOW keeps listening). 1 = start a new run after a pause
#define AUTO_RESTART_PAUSE_MS 5000

#define FFT_SAMPLES           1024    // MUST be a power of 2. Resolution = SAMPLING_FREQ / FFT_SAMPLES (0.39 Hz at 400 Hz)
#define ODR_CODE              0x0C    // ADXL345 BW_RATE value: 0x0D = 800 Hz, 0x0C = 400 Hz, 0x0B = 200 Hz, 0x0A = 100 Hz
#define SAMPLING_FREQ         400.0f  // Must match ODR_CODE (checked below)
#define FFT_AXIS              2       // 0 = X, 1 = Y, 2 = Z

#define PRINT_SPECTRUM        1       // 1 = print the whole averaged spectrum at the end as "F,freq_Hz,amplitude_g"
#define POLL_MS               10      // How often the FIFO is emptied. The FIFO holds 32 samples (80 ms at 400 Hz)

static_assert((FFT_SAMPLES & (FFT_SAMPLES - 1)) == 0, "FFT_SAMPLES must be a power of 2");
static_assert(SAMPLING_FREQ == 3200.0f / (1 << (15 - (ODR_CODE & 0x0F))), "SAMPLING_FREQ does not match ODR_CODE");

// Define for the ESP32 -> sensor
#define SDA_PIN 19 // SDA Pin for I2C data
#define SCL_PIN 20 // SCL Pin for Clock

#define ADXL345_ADDR     0x53 // Address of the ADXL345
// Below are listed specific registers who will be written in or read from as needed.
#define REG_DEVID        0x00 // Device ID when read it should return 0xE5 for a good connection
#define REG_DATARATE     0x2C // Sets the data rate, how often it takes samples
#define REG_POWER_CTL    0x2D // Changes the sensor state to measure (Standby -> measuring)
#define REG_INT_SOURCE   0x30 // The interrupt status register. Bit 7 is DATA_READY, which tells you a new sample is available. Bit 0 is OVERRUN, set when the FIFO filled up.
#define REG_DATA_FORMAT  0x31 // Sets data resolution and range
#define REG_DATAX0       0x32 // The first of six data bytes (X0, X1, Y0, Y1, Z0, Z1). You read all six in one go, and each axis is a 16-bit value split into low and high bytes.
#define REG_FIFO_CTL     0x38 // FIFO mode. 0x00 = bypass (also empties the FIFO), 0x80 = stream (the sensor stores the newest 32 samples)
#define REG_FIFO_STATUS  0x39 // The lower 6 bits tell you how many samples are waiting in the FIFO

// Below is listed the value which is used to convert bits to g 
#define SCALE_G_PER_LSB  0.0039f // 0.0039 g for each LSB

/*
// ESP-NOW
// Uses the default Wi-Fi channel (1), same as the ESP32_NOW_Serial example. If your sender uses another channel, set it here too.
struct EspNowMsg {
  uint8_t mac[6];
  uint8_t len;
  uint8_t data[250];
};
QueueHandle_t rxQueue;
volatile uint32_t rxDropped = 0;   // Packets lost because the queue was full
*/


// BUFFERS
float   vReal[FFT_SAMPLES];        // FFT input, then magnitudes
float   vImag[FFT_SAMPLES];        // FFT imaginary part
float   accum[FFT_SAMPLES / 2];    // Running sum of power per bin
int16_t sampleBuf[FFT_SAMPLES];    // Block being filled by the sampling task (raw LSB, one axis)
ArduinoFFT<float> FFT = ArduinoFFT<float>(vReal, vImag, FFT_SAMPLES, SAMPLING_FREQ);

// SHARED STATE
TaskHandle_t fftTaskHandle;
uint32_t blocksTarget = 1;                 // Number of blocks in one run (set in setup)
volatile bool     fftBusy = false;         // true from "block handed over" until the FFT task has used vReal[]
volatile bool     runFinished = false;     // true when the final report has been printed
volatile uint32_t blocksHandedOver = 0;
volatile uint32_t blocksDone = 0;
volatile uint32_t missedBlocks = 0;        // Blocks dropped because the FFT was still busy (should stay 0)
volatile uint32_t overruns = 0;            // Sensor FIFO overruns (should stay 0)
uint32_t samplesRead = 0;
uint32_t runStartUs = 0, runEndUs = 0;
uint16_t sampleIdx = 0;                    // Only used by the sampling task

// I2C helpers
void write_register(uint8_t reg, uint8_t value) {
  /*
  Queues the reg and value in a buffer and sends it
  to ADXL345_ADDR once endTransmission() is run.
  */
  Wire.beginTransmission(ADXL345_ADDR);
  Wire.write(reg);
  Wire.write(value);
  Wire.endTransmission();
}

uint8_t read_register(uint8_t reg) {
  Wire.beginTransmission(ADXL345_ADDR);
  Wire.write(reg); // What reg to read from
  Wire.endTransmission(false); // Don't close the bus. So the register isn't forgotten before read function.
  Wire.requestFrom((uint8_t)ADXL345_ADDR, (uint8_t)1); // Requests a byte from the formerly selected register
  return Wire.available() ? Wire.read() : 0; // Returns the byte if one arrived, and 0 if not.
}

bool readAxes(int16_t &x, int16_t &y, int16_t &z) {
  /*
  Requests 6 bytes from the accelerometer the bytes include x_high, x_low, y_high, y_low, z_high and z_low.
  After this the function creates 6 empty arrays and fills them with the bytes.
  Lastly it combines x_high and x_low, y_high and y_low, z_high and z_low into each or their own global variables.
  */
  Wire.beginTransmission(ADXL345_ADDR);
  Wire.write(REG_DATAX0); // Starting register, it will go through DATAX0 -> DATAZ1
  if (Wire.endTransmission(false) != 0) return false; // what
  if (Wire.requestFrom((uint8_t)ADXL345_ADDR, (uint8_t)6) != 6) return false; //what

  uint8_t b[6];
  for (int i = 0; i < 6; i++) b[i] = Wire.read();
  x = (int16_t)((b[1] << 8) | b[0]);
  y = (int16_t)((b[3] << 8) | b[2]);
  z = (int16_t)((b[5] << 8) | b[4]);
  return true;
}

void restartFifo() {
  write_register(REG_FIFO_CTL, 0x00);  // bypass: empties the FIFO
  write_register(REG_FIFO_CTL, 0x80);  // stream mode
}


/*
// ESP-NOW receive
// Runs in the Wi-Fi task: keep it SHORT. Only copy the packet into the queue.
#if ESP_ARDUINO_VERSION_MAJOR >= 3
void onEspNowRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  const uint8_t *mac = info->src_addr;
#else
void onEspNowRecv(const uint8_t *mac, const uint8_t *data, int len) {
#endif
  EspNowMsg m;
  memcpy(m.mac, mac, 6);
  m.len = (len > (int)sizeof(m.data)) ? sizeof(m.data) : (uint8_t)len;
  memcpy(m.data, data, m.len);
  if (xQueueSend(rxQueue, &m, 0) != pdTRUE) rxDropped = rxDropped + 1;
}
*/

void packetTask(void *pv) {
  EspNowMsg m;
  for (;;) {
    if (xQueueReceive(rxQueue, &m, portMAX_DELAY) == pdTRUE) {
      handleEspNowPacket(m);
    }
  }
}

// Recording
void beginRun() {
  memset(accum, 0, sizeof(accum));
  blocksHandedOver = 0;
  blocksDone = 0;
  missedBlocks = 0;
  overruns = 0;
  samplesRead = 0;
  sampleIdx = 0;
  fftBusy = false;
  runFinished = false;

  write_register(REG_POWER_CTL, 0x00);   // standby while the FIFO is reset
  restartFifo();
  int16_t x, y, z;
  readAxes(x, y, z);                     // Reading the data registers clears stale flags (per the datasheet)
  read_register(REG_INT_SOURCE);
  runStartUs = micros();
  write_register(REG_POWER_CTL, 0x08);   // measurement on
}

// Called by the sampling task when sampleBuf[] is full.
void handOverBlock() {
  if (fftBusy) {                         // FFT too slow: this block is lost
    missedBlocks = missedBlocks + 1;
    return;
  }
  uint32_t now = micros();
  for (uint16_t i = 0; i < FFT_SAMPLES; i++) {
    vReal[i] = sampleBuf[i] * SCALE_G_PER_LSB;
    vImag[i] = 0.0f;
  }
  runEndUs = now;
  blocksHandedOver = blocksHandedOver + 1;
  fftBusy = true;
  xTaskNotifyGive(fftTaskHandle);
}

void samplingTask(void *pv) {
  for (;;) {
    beginRun();

    while (blocksHandedOver < blocksTarget) {
      // An overrun means samples were lost -> the block being filled is not evenly spaced any more, start it again
      if (read_register(REG_INT_SOURCE) & 0x01) {
        overruns = overruns + 1;
        sampleIdx = 0;
      }

      uint8_t waiting = read_register(REG_FIFO_STATUS) & 0x3F;
      if (waiting > 32) waiting = 32;

      for (uint8_t i = 0; i < waiting; i++) {
        int16_t x, y, z;
        if (readAxes(x, y, z)) {
          samplesRead++;
          sampleBuf[sampleIdx++] = (FFT_AXIS == 0) ? x : (FFT_AXIS == 1) ? y : z;
          if (sampleIdx >= FFT_SAMPLES) {
            handOverBlock();
            sampleIdx = 0;
            if (blocksHandedOver >= blocksTarget) break;
          }
        }
        delayMicroseconds(5);            // Datasheet: at least 5 us between FIFO reads
      }
      vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }

    write_register(REG_POWER_CTL, 0x00); // measurement off

    while (!runFinished) vTaskDelay(pdMS_TO_TICKS(50));  // wait for the FFT task to finish the last block

#if AUTO_RESTART
    vTaskDelay(pdMS_TO_TICKS(AUTO_RESTART_PAUSE_MS));
#else
    vTaskDelete(NULL);                   // Done. The ESP-NOW tasks keep running.
#endif
  }
}

// FFT
void reportRun() {
  const float binHz = SAMPLING_FREQ / FFT_SAMPLES;
  const uint32_t n = blocksDone;

  // mean power -> amplitude in g (Hann window: amplitude = 4 * |X| / N, valid for a steady sine)
  for (uint16_t k = 0; k < FFT_SAMPLES / 2; k++) {
    accum[k] = sqrtf(accum[k] / n) * 4.0f / FFT_SAMPLES;
  }

  // Strongest bin (skip DC), refined with a parabola through the 3 bins around it
  uint16_t pk = 1;
  for (uint16_t k = 2; k < FFT_SAMPLES / 2 - 1; k++) {
    if (accum[k] > accum[pk]) pk = k;
  }
  float a = accum[pk - 1], b = accum[pk], c = accum[pk + 1];
  float den = a - 2.0f * b + c;
  float delta = (den != 0.0f) ? 0.5f * (a - c) / den : 0.0f;
  float peakHz = (pk + delta) * binHz;

  float secs = (runEndUs - runStartUs) / 1e6f;
  float measuredFs = (secs > 0.0f) ? samplesRead / secs : 0.0f;

  Serial.println("===== RUN COMPLETE =====");
  Serial.printf("Blocks: %lu x %d samples = %.2f s of data\n",
                (unsigned long)n, FFT_SAMPLES, n * FFT_SAMPLES / SAMPLING_FREQ);
  Serial.printf("Missed blocks: %lu  Overruns: %lu  ESP-NOW queue drops: %lu\n",
                (unsigned long)missedBlocks, (unsigned long)overruns, (unsigned long)rxDropped);
  Serial.printf("Measured sample rate: %.2f Hz (nominal %.0f Hz)\n", measuredFs, SAMPLING_FREQ);
  Serial.printf("Peak: %.2f Hz, ~%.4f g\n", peakHz, b);
  Serial.printf("Free heap: %lu bytes (lowest so far: %lu)\n",
                (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getMinFreeHeap());

#if PRINT_SPECTRUM
  for (uint16_t k = 1; k < FFT_SAMPLES / 2; k++) {
    Serial.printf("F,%.3f,%.5f\n", k * binHz, accum[k]);
  }
#endif
  Serial.println("========================");
}

void fftTask(void *pv) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);  // sleep until a block is ready

    uint32_t t0 = micros();
    FFT.dcRemoval();                                        vTaskDelay(1);  // the short sleeps let lower-priority tasks and the idle task run
    FFT.windowing(FFTWindow::Hann, FFTDirection::Forward);  vTaskDelay(1);
    FFT.compute(FFTDirection::Forward);                     vTaskDelay(1);
    FFT.complexToMagnitude();
    for (uint16_t k = 0; k < FFT_SAMPLES / 2; k++) accum[k] += vReal[k] * vReal[k];
    uint32_t dt = micros() - t0;

    fftBusy = false;                          // vReal[] is free again; the sampling task may hand over the next block
    blocksDone = blocksDone + 1;

    Serial.printf("Block %lu/%lu done (FFT took %lu ms)\n",
                  (unsigned long)blocksDone, (unsigned long)blocksTarget, (unsigned long)(dt / 1000));

    if (blocksDone >= blocksTarget) {
      reportRun();
      runFinished = true;
    }
  }
}

void setup() {
  Serial.begin(921600);
  delay(1000);

  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(400000);

  if (read_register(REG_DEVID) != 0xE5) {
    Serial.println("ADXL345 not found! Check wiring, pins and address.");
    while (true) delay(1000);
  }

  write_register(REG_DATA_FORMAT, 0x0B);   // full resolution, +/-16 g
  write_register(REG_DATARATE, ODR_CODE);
  write_register(REG_POWER_CTL, 0x00);     // standby until the run starts

  // Number of FFT blocks that make up RECORD_SECONDS (rounded to the nearest whole block)
  blocksTarget = (uint32_t)(RECORD_SECONDS * SAMPLING_FREQ / FFT_SAMPLES + 0.5f);
  if (blocksTarget < 1) blocksTarget = 1;
  Serial.printf("RECORD_SECONDS=%d -> %lu blocks of %d samples = %.2f s\n",
                RECORD_SECONDS, (unsigned long)blocksTarget, FFT_SAMPLES,
                blocksTarget * FFT_SAMPLES / SAMPLING_FREQ);

  Serial.printf("Free heap before starting tasks: %lu bytes\n", (unsigned long)ESP.getFreeHeap());

  // Stack sizes are in bytes. Priorities: sampling 4 > packets 3 > fft 2
  xTaskCreate(fftTask,      "fft",      6144, NULL, 2, &fftTaskHandle);  // created first: the sampling task needs its handle
  xTaskCreate(packetTask,   "packets",  4096, NULL, 3, NULL);
  xTaskCreate(samplingTask, "sampling", 3072, NULL, 4, NULL);
}

void loop() {
  delay(1000);   // Everything happens in the tasks
}
