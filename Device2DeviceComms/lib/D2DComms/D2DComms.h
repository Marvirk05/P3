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

static constexpr size_t MAX_PAYLOADS_PER_PACKET = ESP_NOW_MAX_DATA_LEN / sizeof(Payload); // 250 / 8 = 31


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

    /// @param p message of payload type
    /// @param receiverMac Mac address of the receiver given in an array of length 6 with `uint8_t` type bytes
    /// @return true if the receiving end PHY acked, false if error occured and operation failed.
    bool send_to(const Payload& p, const uint8_t* receiverMac);
    /// @param p Pointer to first payload in array
    /// @param count Amount of paylaods to send
    /// @param receiverMac The mac address of the device we are sending to.
    /// @return true if the receiving end PHY acked, false if error occured and operation failed.
    bool send_to(const Payload* p, const size_t count, const uint8_t* receiverMac);

    /// @brief Absolutely no fail-safes are in-place for this function so be careful when using.
    /// @param data The start of the array of data to be sent
    /// @param len The amount of bytes to send, MUST BE SMALLER THAN ESP_NOW_MAX_DATA_LEN.
    /// @param mac The mac address to send to
    /// @return true if the receiving end PHY acked, false if error occured and operation failed.
    bool send_raw(const uint8_t* data, size_t len, const uint8_t* mac);

    /// @brief 
    /// @param timeout Time in miliseconds to wait for packets
    /// @param output_array A reference to the array which gets the payload
    void recv(const int timeout, RxItem* output_item);

    /// @brief Simply adds the device to the communication list
    /// @param mac The mac address of the device to register
    /// @param freeze_on_fail Whether the program should halt when an error occurs
    /// @return returns true if operation succeeded or device was already in registered mac list, returns false if an error occured.
    bool register_device(const uint8_t mac[6], bool freeze_on_fail = true);

    /// @brief Simply returns a boolean stating whether a mac address has already been registered
    /// @param mac The mac address to be tested
    /// @return bool
    bool is_registered(const uint8_t mac[6]);

    // Gets the private variable _devices_connected.
    uint8_t get_amount_devices_connect();

    // Returns the amount of messages waiting in the queue.
    uint8_t messages_waiting();

    // Returns true if there are any messages waiting in the queue, false otherwise.
    bool has_message();
};

