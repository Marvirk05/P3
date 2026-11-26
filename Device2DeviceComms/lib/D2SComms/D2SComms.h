#pragma once
#include <Arduino.h>
#include "D2DComms.h"

#define MAX_DEVICES_PER_WING 5
#define LED_BUILTIN 15

class DeviceToServerComms
{
private:
    DeviceToDeviceComms _D2DComms = DeviceToDeviceComms();
    uint8_t _wing_devices[MAX_DEVICES_PER_WING][6]; // allow a maximum of 5 devices on a wing
    uint8_t _devices_on_wing = 0;
public:
    /// @brief The function to initialize DeviceToServerComms.
    /// @param wing_devices An `n` by 6 array containing all mac addresses on the wing in descending prioritized order (`n` devices, including server and self), index 0 be the server (highest priority), and index -1 must be the device farthest from the server.
    /// @param devices_on_wing The amount of devices on wing (including server and self)
    void begin(uint8_t (&wing_devices)[][6], uint8_t devices_on_wing);

    bool send();

    bool recv();

    void register_wing_devices();
};

