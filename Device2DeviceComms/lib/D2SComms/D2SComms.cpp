#include <Arduino.h>
#include "D2SComms.h"

void DeviceToServerComms::begin(uint8_t (&wing_devices)[][6], uint8_t devices_on_wing) {
    _D2DComms.begin();

    if (devices_on_wing > MAX_DEVICES_PER_WING) {
        Serial.printf("More devices on wing than possible: %u, max is %u\n", devices_on_wing, MAX_DEVICES_PER_WING);
        while(1) {digitalWrite(LED_BUILTIN, HIGH); delay(100); digitalWrite(LED_BUILTIN, LOW); delay(100);}
    } else {
        memcpy(_wing_devices, wing_devices, devices_on_wing*6);
    }

}

