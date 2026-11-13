/*
  ADXL345 (GY-291) on Beetle ESP32-C6 - raw I2C, no extra library

  Wiring:
    VCC -> 3V3
    GND -> GND
    SDA -> GPIO19
    SCL -> GPIO20
    CS  -> 3V3   (selects I2C mode)
    SDO -> GND   (I2C address 0x53)
*/

#include <Wire.h>

#define SDA_PIN 19
#define SCL_PIN 20

#define ADXL345_ADDR     0x53   // 0x1D if SDO is tied to 3V3
#define REG_DEVID        0x00   // should read 0xE5
#define REG_BW_RATE      0x2C
#define REG_POWER_CTL    0x2D
#define REG_DATA_FORMAT  0x31
#define REG_DATAX0       0x32   // 6 bytes: X0 X1 Y0 Y1 Z0 Z1

// In full resolution mode the scale is 3.9 mg per LSB
#define SCALE_G_PER_LSB  3.9f

void writeRegister(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(ADXL345_ADDR);
  Wire.write(reg);
  Wire.write(value);
  Wire.endTransmission();
}

uint8_t readRegister(uint8_t reg) {
  Wire.beginTransmission(ADXL345_ADDR);
  Wire.write(reg);
  Wire.endTransmission(false);           // repeated start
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

  // Little endian: low byte first
  x = (int16_t)((b[1] << 8) | b[0]);
  y = (int16_t)((b[3] << 8) | b[2]);
  z = (int16_t)((b[5] << 8) | b[4]);
  return true;
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(400000);                 // 400 kHz fast mode

  uint8_t id = readRegister(REG_DEVID);
  Serial.print("Device ID: 0x");
  Serial.println(id, HEX);

  if (id != 0xE5) {
    Serial.println("ADXL345 not found! Check wiring, pins and address.");
    while (true) delay(1000);
  }

  writeRegister(REG_DATA_FORMAT, 0x08);  // full resolution, +/-2g
  writeRegister(REG_BW_RATE, 0x0A);      // 100 Hz output data rate
  writeRegister(REG_POWER_CTL, 0x08);    // measurement mode on

  Serial.println("ADXL345 ready");
}

void loop() {
  int16_t x, y, z;

  if (readAxes(x, y, z)) {
    Serial.print("X: ");
    Serial.print(x * SCALE_G_PER_LSB, 2);
    Serial.print(" g  Y: ");
    Serial.print(y * SCALE_G_PER_LSB, 2);
    Serial.print(" g  Z: ");
    Serial.print(z * SCALE_G_PER_LSB, 2);
    Serial.println(" g");
  } else {
    Serial.println("Read error");
  }

  delay(100);
}
