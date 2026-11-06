#pragma once
#include "ESP32_NOW_Serial.h"
#include "MacAddress.h"

class DeviceToDeviceComms
{
public:
    // assumes that the esp_now connection to the receiver is already established
    bool send_to(const String& message, ESP_NOW_Serial_Class receiver);

    // Outputs to output array
    bool receive_from(const int timeout, int& output_array);
};

