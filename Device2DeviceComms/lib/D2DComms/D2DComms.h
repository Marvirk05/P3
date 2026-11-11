#pragma once
#include "ESP32_NOW_Serial.h"
#include "MacAddress.h"

#define MAX_DEVICES 16 // max devices we allow

class DeviceToDeviceComms
{
private:
    uint8_t _this_mac[6];
    uint8_t _devices_connected = 0;
public:
    uint8_t registered_macs[MAX_DEVICES][6];
    volatile bool sendDone = false, sendOk = false;

    // initialization function
    DeviceToDeviceComms(const uint8_t *mac);

    // assumes that the esp_now connection to the receiver is already established
    // if another message format is found to be more useful just use overloaded functions
    bool send_to(const String& message, ESP_NOW_Serial_Class receiver);

    // Outputs to output array
    bool receive_from(const int timeout, int& output_array);

    // to register a mac address and open communication
    bool register_device(uint8_t mac[6], bool freeze_on_fail = true);

    // to check if a mac address is registered
    bool is_registered(uint8_t mac[6]);

    
    #if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
    void onSent(const wifi_tx_info_t *info, esp_now_send_status_t status)
    #else
    void onSent(const uint8_t *mac, esp_now_send_status_t status)
    #endif
    {
    sendOk = (status == ESP_NOW_SEND_SUCCESS);
    sendDone = true;
    }
};

