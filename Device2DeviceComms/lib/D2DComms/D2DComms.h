#pragma once
#include "ESP32_NOW_Serial.h"
#include "MacAddress.h"
#include <WiFi.h>

/////// Data stracture of packet sent ///////
typedef struct __attribute__((packed)) {
  uint32_t seq;
  uint16_t  data1;
  uint16_t data2;
} Payload;           // must be identical in sender and receiver

/////// Data stracture of packet received ///////
struct RxItem { 
    uint8_t src_mac[6]; 
    int8_t rssi; 
    Payload data; 
};

/////// Sendint object ///////
#define MAX_DEVICES 16 // max devices we allow

class DeviceToDeviceComms
{
private:
    uint8_t _this_mac[6];
    uint8_t _devices_connected = 0;
public:
    uint8_t registered_macs[MAX_DEVICES][6];

    // initialization function
    bool begin();

    // assumes that the esp_now connection to the receiver is already established
    // if another message format is found to be more useful just use overloaded functions
    bool send_to(Payload p, const uint8_t* receiverMac);

    // Outputs to output array
    void recv(const int timeout, RxItem* output_item);

    // to register a mac address and open communication
    bool register_device(const uint8_t mac[6], bool freeze_on_fail = true);

    // to check if a mac address is registered
    bool is_registered(const uint8_t mac[6]);

    uint8_t get_amount_devices_connect();

    uint8_t messages_waiting();

    bool has_message();
};

