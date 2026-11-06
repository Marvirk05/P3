#pragma once // seems to ignore libraries if header file is already included
#include <Arduino.h>
#include "ESP32_NOW_Serial.h"
#include "MacAddress.h"

class DeviceToDeviceComms
{
public:
    static constexpr size_t MAX_MACS = 16;
    MacAddress known_macs[MAX_MACS] = {};
    bool test();
};