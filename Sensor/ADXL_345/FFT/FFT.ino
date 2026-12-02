/*
  ADXL345 (GY-291) on Beetle ESP32-C6 (I2C)

  Wiring:
    VCC -> 3V3, 
    GND -> GND, 
    SDA -> GPIO19, 
    SCL -> GPIO20,
    CS  -> 3V3, 
    SDO -> GND (address 0x53)
*/

#include <Wire.h>
#include <arduinoFFT.h>

// SETTINGS
#define RECORD_SECONDS        60      // How long one run lasts. Rounded to whole FFT blocks (one block = 2.56 s at the default settings). Every block prints 511 lines.
#define AUTO_RESTART          0       // Only used by the example in loop(). 0 = measure once, then idle. 1 = measure again after a pause
#define AUTO_RESTART_PAUSE_MS 5000

#define FFT_SAMPLES           1024    // MUST be a power of 2. Resolution = SAMPLING_FREQ / FFT_SAMPLES (0.39 Hz at 400 Hz)
#define ODR_CODE              0x0C    // ADXL345 BW_RATE value: 0x0D = 800 Hz, 0x0C = 400 Hz, 0x0B = 200 Hz, 0x0A = 100 Hz
#define SAMPLING_FREQ         400.0f  // Must match ODR_CODE (checked below)
#define FFT_AXIS              2       // 0 = X, 1 = Y, 2 = Z

#define PRINT_SPECTRUM        1       // 1 = print every point of every block's spectrum on Serial as "F,block,freq_Hz,amplitude_g"
// Serial output per block:  F,block,freq_Hz,amplitude_g   (spectrum, only if PRINT_SPECTRUM = 1)
//                           P,block,freq_Hz,amplitude_g   (detected peaks, strongest first)
//                           T,block,fft_us,total_us       (timing, see fftTask)

// PEAK DETECTION
#define MAX_PEAKS             10      // Size of the peak array used in loop(). measurePeaks() itself takes any size.
#define PEAK_MIN_G            0.002f  // A peak must be at least this large (absolute, in g) ...
#define PEAK_REL_MIN          0.10f   // ... and at least this fraction of the strongest peak (0.10 = 10 %)

#define POLL_MS               10      // How often the FIFO is emptied. The FIFO holds 32 samples (80 ms at 400 Hz)

static_assert((FFT_SAMPLES & (FFT_SAMPLES - 1)) == 0, "FFT_SAMPLES must be a power of 2");
static_assert(SAMPLING_FREQ == 3200.0f / (1 << (15 - (ODR_CODE & 0x0F))), "SAMPLING_FREQ does not match ODR_CODE");

// One spectral peak
struct Peak {
  float freq;   // Hz
  float amp;    // g
};

// Defined further down, declared here because fftTask() uses it
uint8_t findPeaks(const float *spec, Peak *out, uint8_t maxOut);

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


// BUFFERS
float   vReal[FFT_SAMPLES];        // FFT input, then the amplitude spectrum in g (first half of the array)
float   vImag[FFT_SAMPLES];        // FFT imaginary part
int16_t sampleBuf[FFT_SAMPLES];    // Block being filled by the sampling task (raw LSB, one axis)
ArduinoFFT<float> FFT = ArduinoFFT<float>(vReal, vImag, FFT_SAMPLES, SAMPLING_FREQ);

// SHARED STATE
TaskHandle_t fftTaskHandle;
TaskHandle_t samplingTaskHandle;
uint32_t blocksTarget = 1;                 // Number of blocks in one run (set in setup)
volatile bool     fftBusy = false;         // true from "block handed over" until the FFT task has used vReal[]
volatile bool     runFinished = true;      // true while idle / when the last run is complete (the last block's spectrum is in vReal[])
volatile uint32_t blocksHandedOver = 0;
volatile uint32_t blocksDone = 0;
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


// Recording
void beginRun() {
  blocksHandedOver = 0;
  blocksDone = 0;
  sampleIdx = 0;
  fftBusy = false;

  write_register(REG_POWER_CTL, 0x00);   // standby while the FIFO is reset
  restartFifo();
  int16_t x, y, z;
  readAxes(x, y, z);                     // Reading the data registers clears stale flags (per the datasheet)
  read_register(REG_INT_SOURCE);
  write_register(REG_POWER_CTL, 0x08);   // measurement on
}

// Called by the sampling task when sampleBuf[] is full.
void handOverBlock() {
  if (fftBusy) return;                   // FFT too slow: this block is lost

  for (uint16_t i = 0; i < FFT_SAMPLES; i++) {
    vReal[i] = sampleBuf[i] * SCALE_G_PER_LSB;
    vImag[i] = 0.0f;
  }
  blocksHandedOver = blocksHandedOver + 1;
  fftBusy = true;
  xTaskNotifyGive(fftTaskHandle);
}

void samplingTask(void *pv) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);   // sleep until measurePeaks() asks for a run
    beginRun();

    while (blocksHandedOver < blocksTarget) {
      // An overrun means samples were lost -> the block being filled is not evenly spaced any more, start it again
      if (read_register(REG_INT_SOURCE) & 0x01) {
        sampleIdx = 0;
      }

      uint8_t waiting = read_register(REG_FIFO_STATUS) & 0x3F;
      if (waiting > 32) waiting = 32;

      for (uint8_t i = 0; i < waiting; i++) {
        int16_t x, y, z;
        if (readAxes(x, y, z)) {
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

    write_register(REG_POWER_CTL, 0x00); // measurement off, then back to sleep until the next run
  }
}

// FFT
// Prints every point of the current block's amplitude spectrum (DC bin skipped) as "F,block,freq_Hz,amplitude_g"
void printSpectrum(uint32_t block) {
  const float binHz = SAMPLING_FREQ / FFT_SAMPLES;
  for (uint16_t k = 1; k < FFT_SAMPLES / 2; k++) {
    Serial.printf("F,%lu,%.3f,%.5f\n", (unsigned long)block, k * binHz, vReal[k]);
  }
}

void fftTask(void *pv) {
  Peak peaks[MAX_PEAKS];

  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);  // sleep until a block is ready

    const uint32_t tStart = micros();         // from here until fftBusy = false, this block occupies vReal[]
    uint32_t fftUs = 0;                       // pure FFT calculation time (the vTaskDelay(1) pauses are NOT counted)
    uint32_t t;

    // Every step is timed on its own. The short sleeps in between let lower-priority tasks and the idle task run.
    t = micros();
    FFT.dcRemoval();
    fftUs += micros() - t;
    vTaskDelay(1);

    t = micros();
    FFT.windowing(FFTWindow::Hann, FFTDirection::Forward);
    fftUs += micros() - t;
    vTaskDelay(1);

    t = micros();
    FFT.compute(FFTDirection::Forward);
    fftUs += micros() - t;
    vTaskDelay(1);

    t = micros();
    FFT.complexToMagnitude();
    // magnitude -> amplitude in g (Hann window: amplitude = 4 * |X| / N, valid for a steady sine)
    for (uint16_t k = 0; k < FFT_SAMPLES / 2; k++) vReal[k] *= 4.0f / FFT_SAMPLES;
    fftUs += micros() - t;

    // Peaks of THIS block (must happen before vReal[] is released)
    const uint8_t nPeaks = findPeaks(vReal, peaks, MAX_PEAKS);

    const uint32_t block = blocksDone + 1;
#if PRINT_SPECTRUM
    printSpectrum(block);
#endif
    for (uint8_t i = 0; i < nPeaks; i++) {
      Serial.printf("P,%lu,%.2f,%.5f\n", (unsigned long)block, peaks[i].freq, peaks[i].amp);
    }

    // Timing: fft_us = calculation only, total_us = everything up to here (FFT + sleeps + peaks + printing).
    // total_us must stay well below one block's recording time (FFT_SAMPLES / SAMPLING_FREQ = 2.56 s = 2,560,000 us),
    // otherwise the next block arrives while vReal[] is still busy and is dropped.
    const uint32_t totalUs = micros() - tStart;
    Serial.printf("T,%lu,%lu,%lu\n", (unsigned long)block, (unsigned long)fftUs, (unsigned long)totalUs);

    fftBusy = false;                          // vReal[] is free again; the sampling task may hand over the next block
    blocksDone = block;

    if (blocksDone >= blocksTarget) runFinished = true;   // last block done (its spectrum stays in vReal[])
  }
}

// Peak search
// Looks for local maxima in an amplitude spectrum (first FFT_SAMPLES / 2 entries, in g) and writes the strongest
// ones to out[], strongest first. Returns how many were written (0 .. maxOut).
uint8_t findPeaks(const float *spec, Peak *out, uint8_t maxOut) {
  if (maxOut == 0) return 0;
  const float binHz = SAMPLING_FREQ / FFT_SAMPLES;
  const uint16_t half = FFT_SAMPLES / 2;

  // Strongest bin (skip DC), used for the relative threshold
  float maxAmp = 0.0f;
  for (uint16_t k = 1; k < half; k++) {
    if (spec[k] > maxAmp) maxAmp = spec[k];
  }
  float threshold = PEAK_REL_MIN * maxAmp;
  if (threshold < PEAK_MIN_G) threshold = PEAK_MIN_G;

  uint8_t count = 0;
  for (uint16_t k = 1; k < half - 1; k++) {
    float a = spec[k - 1], b = spec[k], c = spec[k + 1];
    if (!(b > a && b >= c && b >= threshold)) continue;   // not a peak

    // Refine the frequency with a parabola through the 3 bins around the peak
    float den = a - 2.0f * b + c;
    float delta = (den != 0.0f) ? 0.5f * (a - c) / den : 0.0f;

    // Insert into the sorted list (drops the weakest one if the list is full)
    uint8_t pos = (count < maxOut) ? count : maxOut - 1;
    if (count == maxOut && b <= out[pos].amp) continue;
    if (count < maxOut) count++;
    while (pos > 0 && out[pos - 1].amp < b) {
      out[pos] = out[pos - 1];
      pos--;
    }
    out[pos].amp  = b;
    out[pos].freq = (k + delta) * binHz;
  }
  return count;
}

// Records one run (RECORD_SECONDS), printing the spectrum of every block on the way (if PRINT_SPECTRUM),
// and returns the peaks of the last block.
// Fills peaks[] with up to maxPeaks entries, strongest first, and returns how many it found.
// Returns 0 straight away if a run is already in progress.
uint8_t measurePeaks(Peak *peaks, uint8_t maxPeaks) {
  if (!runFinished) return 0;                 // a run is already going
  runFinished = false;
  xTaskNotifyGive(samplingTaskHandle);        // wake the sampling task
  while (!runFinished) vTaskDelay(pdMS_TO_TICKS(50));   // wait for the FFT task to finish the last block

  return findPeaks(vReal, peaks, maxPeaks);   // vReal[] still holds the last block's spectrum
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

  // Stack sizes are in bytes. Priorities: sampling 4 > fft 2
  xTaskCreate(fftTask,      "fft",      6144, NULL, 2, &fftTaskHandle);       // created first: the sampling task needs its handle
  xTaskCreate(samplingTask, "sampling", 3072, NULL, 4, &samplingTaskHandle);  // sleeps until measurePeaks() is called
}

// Example of how to use measurePeaks()
// The peaks of every block are already printed by fftTask ("P,block,freq_Hz,amplitude_g").
// measurePeaks() still returns the peaks of the LAST block, in case the rest of your program needs them.
void loop() {
  Peak peaks[MAX_PEAKS];
  uint8_t n = measurePeaks(peaks, MAX_PEAKS);

  Serial.printf("Run finished. Last block had %u peaks.\n", n);

#if AUTO_RESTART
  delay(AUTO_RESTART_PAUSE_MS);
#else
  while (true) delay(1000);                // measure once, then idle
#endif
}