#pragma once
#include <Arduino.h>
#include "D2DComms.h"

#define MAX_DEVICES_PER_WING 5
#define LED_PIN 15

class DeviceToServerComms
{
private:
    DeviceToDeviceComms _D2DComms = DeviceToDeviceComms();
    uint8_t _wing_devices[MAX_DEVICES_PER_WING][6]; // allow a maximum of 5 devices on a wing
    uint8_t _devices_on_wing = 0;
    uint8_t _current_highest_prio_device;
    uint8_t _self_index_on_wing;
    uint8_t _this_mac[6];

    void send_received_measurements_to_sending_queue();
public:
    /// @brief The function to initialize DeviceToServerComms.
    /// @param wing_devices An `n` by 6 array containing all mac addresses on the wing in ascending prioritized order (`n` devices, including server and self), index 0 be the server (lowest priority), and index -1 must be the device farthest from the server (highest priority).
    /// @param devices_on_wing The amount of devices on wing (including server and self)
    void begin(uint8_t (&wing_devices)[][6], uint8_t devices_on_wing);

    bool send();

    bool send_received_measurements();

    bool recv();

    void register_wing_devices();
};

//////////////////////////////////// EXTRA FUNCTIONS ////////////////////////////////////
int mac_index_in_list(const uint8_t (&list)[][6], int len, const uint8_t *mac);