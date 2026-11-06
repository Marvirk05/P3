#include <D2DComms.h>

DeviceToDeviceComms testing;

void setup() {
    Serial.begin(115200);
}

void loop() {
    testing.test();
}