/*
  ADXL345 (GY-291) on Beetle ESP32-C6 (800 Hz over I2C)

  Wiring:
    VCC -> 3V3, 
    GND -> GND, 
    SDA -> GPIO19, 
    SCL -> GPIO20,
    CS  -> 3V3, 
    SDO -> GND (address 0x53)
*/

#include <Wire.h>

#define SDA_PIN 19 // SDA Pin for I2C data
#define SCL_PIN 20 // SCL Pin for Clock

#define ADXL345_ADDR     0x53 // Address of the ADXL345
// Below are listed specific registers who will be written in or read from as needed.
#define REG_DEVID        0x00 // Device ID when read it should return 0xE5 for a good connection
#define REG_DATARATE     0x2C // Sets the data rate, how often it takes samples
#define REG_POWER_CTL    0x2D // Changes the sensor state to measure (Standby -> measuring)
#define REG_INT_SOURCE   0x30 // The interrupt status register. Bit 7 is DATA_READY, which tells you a new sample is available.
#define REG_DATA_FORMAT  0x31 // Sets data resolution and range
#define REG_DATAX0       0x32 // The first of six data bytes (X0, X1, Y0, Y1, Z0, Z1). You read all six in one go, and each axis is a 16-bit value split into low and high bytes.
// Below is listed the value which is used to convert bits to g 
#define SCALE_G_PER_LSB  0.0039f // 0.0039 g for each LSB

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

void read_register(uint8_t reg) {
  Wire.beginTransmission(ADXL345_ADDR);
  Wire.write(reg); // What reg to read from
  Wire.endTransmission(false); // Don't close the bus. So the register isn't forgotten before read function.
  Wire.requestFrom((uint8_t)ADXL345_ADDR, (uint8_t)1); // Requests a byte from the formerly selected register
  return Wire.available() ? Wire.read() : 0; // Returns the byte if one arrived, and 0 if not.
}

bool readAxes(int16_t &x, int16_t &y, int16_t &z) {
  /*
  
  */
  Wire.beginTransmission(ADXL345_ADDR);
  Wire.write(REG_DATAX0); // Starting register, it will go through DATAX0 -> DATAZ1
  uint8_t status = Wire.endTransmission(false);   // Transmit, and store the result in status
  if (status != 0) return false;                  // Checks if it failed

  if (Wire.requestFrom((uint8_t)ADXL345_ADDR, (uint8_t)6) != 6) return false; // Requests 6 bytes from the sensor, if it gets more or less than 6, then i returns false.

  uint8_t b[6]; // empty array
  for (int i = 0; i < 6; i++) b[i] = Wire.read(); //fills the 6 arrays 

  // Takes two bytes and "or's" them into one byte.
  x = (int16_t)((b[1] << 8) | b[0]); // x high byte and x low byte. << Shifts the x high byte with 8 bits so there's room for the low bytes.
  y = (int16_t)((b[3] << 8) | b[2]); // y high byte and y low byte. << Shifts the y high byte with 8 bits so there's room for the low bytes.
  z = (int16_t)((b[5] << 8) | b[4]); // z high byte and z low byte. << Shifts the z high byte with 8 bits so there's room for the low bytes.
  return true;
}
// Defining global variables
uint32_t sampleCount = 0;
uint32_t lastReport  = 0;
int16_t  x, y, z;

void setup() {
  Serial.begin(115200); //Opens serial monitor
  delay(1000); 

  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(400000);

  if (read_register(REG_DEVID) != 0xE5) { // Checks if the connection to the sensor is correct. Formerly a while loop with a Delay, so background tasks could be kept running.
    Serial.println("ADXL345 not found! Check wiring, pins and address."); 
  }

  write_register(REG_DATA_FORMAT, 0x08);  // full resolution, +/-2g changed from 0x08 -> 0x0B = +/- 2g -> +/- 16g
  write_register(REG_BW_RATE, 0x0D);      // 100 Hz output data rate changed from 0x0A -> 0x0D = 100 Hz -> 800 Hz
  write_register(REG_POWER_CTL, 0x08);    // measurement mode on

  Serial.println("ADXL345 ready, sampling at 800 Hz");
  lastReport = millis();
}

}

void loop() {
  if (read_register(REG_INT_SOURCE) & 0x80) {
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
