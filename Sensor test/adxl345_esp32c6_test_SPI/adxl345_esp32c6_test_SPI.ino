/*
  ADXL345 (GY-291) on Beetle ESP32-C6 - SPI version (3200 Hz)

  Wiring:
    VCC -> 3V3
    GND -> GND
    SCL -> GPIO23 (SCK)
    SDA -> GPIO22 (MOSI)
    SDO -> GPIO21 (MISO)
    CS  -> GPIO7 (any free GPIO, change CS_PIN below)

  SPI settings required by the ADXL345: mode 3, MSB first, max 5 MHz.
  The datasheet recommends >= 2 MHz for the 3200 Hz output data rate.
*/

#include <SPI.h>

#define SCK_PIN   23
#define MISO_PIN  21
#define MOSI_PIN  22
#define CS_PIN    7

#define SPI_SPEED_HZ     2000000   // 2 MHz, safe on a breadboard (max 5 MHz)

#define REG_DEVID        0x00      // should read 0xE5
#define REG_BW_RATE      0x2C
#define REG_POWER_CTL    0x2D
#define REG_INT_SOURCE   0x30      // bit 7 = DATA_READY
#define REG_DATA_FORMAT  0x31
#define REG_DATAX0       0x32

#define READ_BIT         0x80      // bit 7 = 1 -> read
#define MULTI_BIT        0x40      // bit 6 = 1 -> auto-increment address

#define ODR_3200HZ       0x0F
#define SCALE_G_PER_LSB  0.0039f   // full resolution: 3.9 mg per LSB

SPISettings adxlSettings(SPI_SPEED_HZ, MSBFIRST, SPI_MODE3);

void writeRegister(uint8_t reg, uint8_t value) {
  SPI.beginTransaction(adxlSettings);
  digitalWrite(CS_PIN, LOW);
  SPI.transfer(reg & 0x3F);          // bit 7 = 0 -> write
  SPI.transfer(value);
  digitalWrite(CS_PIN, HIGH);
  SPI.endTransaction();
}

uint8_t readRegister(uint8_t reg) {
  SPI.beginTransaction(adxlSettings);
  digitalWrite(CS_PIN, LOW);
  SPI.transfer(reg | READ_BIT);
  uint8_t value = SPI.transfer(0x00);
  digitalWrite(CS_PIN, HIGH);
  SPI.endTransaction();
  return value;
}

void readAxes(int16_t &x, int16_t &y, int16_t &z) {
  uint8_t b[6];

  SPI.beginTransaction(adxlSettings);
  digitalWrite(CS_PIN, LOW);
  SPI.transfer(REG_DATAX0 | READ_BIT | MULTI_BIT);   // burst read 6 bytes
  for (int i = 0; i < 6; i++) b[i] = SPI.transfer(0x00);
  digitalWrite(CS_PIN, HIGH);
  SPI.endTransaction();

  // Little endian: low byte first
  x = (int16_t)((b[1] << 8) | b[0]);
  y = (int16_t)((b[3] << 8) | b[2]);
  z = (int16_t)((b[5] << 8) | b[4]);
}

uint32_t sampleCount = 0;
uint32_t lastReport  = 0;
int16_t  x = 0, y = 0, z = 0;

void setup() {
  Serial.begin(115200);
  delay(1000);

  pinMode(CS_PIN, OUTPUT);
  digitalWrite(CS_PIN, HIGH);        // idle high (not selected)

  // Pass -1 as SS: we control CS ourselves
  SPI.begin(SCK_PIN, MISO_PIN, MOSI_PIN, -1);

  uint8_t id = readRegister(REG_DEVID);
  Serial.print("Device ID: 0x");
  Serial.println(id, HEX);

  if (id != 0xE5) {
    Serial.println("ADXL345 not found! Check wiring and pins (CS must NOT be on 3V3).");
    while (true) delay(1000);
  }

  writeRegister(REG_DATA_FORMAT, 0x08);   // full resolution, +/-2g, 4-wire SPI
  writeRegister(REG_BW_RATE, ODR_3200HZ);
  writeRegister(REG_POWER_CTL, 0x08);     // measurement mode

  Serial.println("ADXL345 ready (SPI), sampling at 3200 Hz");
  lastReport = millis();
}

void loop() {
  // Only read when the sensor has a fresh sample
  if (readRegister(REG_INT_SOURCE) & 0x80) {
    readAxes(x, y, z);
    sampleCount++;
  }

  // Once per second: print the real sample rate and the latest sample
  if (millis() - lastReport >= 1000) {
    Serial.print("Samples/s: ");
    Serial.print(sampleCount);
    Serial.print("  | X: ");
    Serial.print(x * SCALE_G_PER_LSB, 2);
    Serial.print(" g  Y: ");
    Serial.print(y * SCALE_G_PER_LSB, 2);
    Serial.print(" g  Z: ");
    Serial.print(z * SCALE_G_PER_LSB, 2);
    Serial.println(" g");

    sampleCount = 0;
    lastReport += 1000;
  }
}
