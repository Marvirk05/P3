/*
  ADXL345 (GY-291) on Beetle ESP32-C6 (800 Hz over I2C)

  Wiring:
    VCC -> 3V3, 
    GND -> GND, 
    SDA -> GPIO19, 
    SCL -> GPIO20,
    CS  -> 3V3, 
    SDO -> GND (address 0x53)

  The sensor produces 800 samples/s. The loop only reads when the sensor
  says new data is ready, counts the samples, and prints one summary line
  per second so Serial printing doesn't slow the sampling down.
*/

#include <Wire.h>

#define SDA_PIN 19
#define SCL_PIN 20

#define ADXL345_ADDR     0x53
#define REG_DEVID        0x00
#define REG_BW_RATE      0x2C
#define REG_POWER_CTL    0x2D
#define REG_INT_SOURCE   0x30   // bit 7 = DATA_READY
#define REG_DATA_FORMAT  0x31
#define REG_DATAX0       0x32

#define SCALE_G_PER_LSB  0.0039f

void writeRegister(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(ADXL345_ADDR);
  Wire.write(reg);
  Wire.write(value);
  Wire.endTransmission();
}

uint8_t readRegister(uint8_t reg) {
  Wire.beginTransmission(ADXL345_ADDR);
  Wire.write(reg);
  Wire.endTransmission(false);
  Wire.requestFrom((uint8_t)ADXL345_ADDR, (uint8_t)1);
  return Wire.available() ? Wire.read() : 0;
}

bool readAxes(int16_t &x, int16_t &y, int16_t &z) {
  Wire.beginTransmission(ADXL345_ADDR);
  Wire.write(REG_DATAX0);
  if (Wire.endTransmission(false) != 0) return false;

  if (Wire.requestFrom((uint8_t)ADXL345_ADDR, (uint8_t)6) != 6) return false;

  uint8_t b[6];
  for (int i = 0; i < 6; i++) b[i] = Wire.read();

  x = (int16_t)((b[1] << 8) | b[0]);
  y = (int16_t)((b[3] << 8) | b[2]);
  z = (int16_t)((b[5] << 8) | b[4]);
  return true;
}

uint32_t sampleCount = 0;
uint32_t lastReport  = 0;
int16_t  x, y, z;

void setup() {
  Serial.begin(115200);
  delay(1000);

  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(400000);

  if (readRegister(REG_DEVID) != 0xE5) {
    Serial.println("ADXL345 not found! Check wiring, pins and address.");
    while (true) delay(1000);
  }

  writeRegister(REG_DATA_FORMAT, 0x0B);  // full resolution, +/-2g changed from 0x08 -> 0x0B = +/- 2g -> +/- 16g
  writeRegister(REG_BW_RATE, 0x0D);      // 100 Hz output data rate changed from 0x0A -> 0x0D = 100 Hz -> 800 Hz
  writeRegister(REG_POWER_CTL, 0x08);    // measurement mode on

  Serial.println("ADXL345 ready, sampling at 800 Hz");
  lastReport = millis();
}

void loop() {
  // Only read when the sensor has a fresh sample
  if (readRegister(REG_INT_SOURCE) & 0x80) {
    if (readAxes(x, y, z)) sampleCount++;
  }

  // Once per second: print the rate and the latest sample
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
