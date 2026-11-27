/*
Library for allowing Device to Device communication in an ESP32 Setup, NOT GENERAL PURPOSE unless packet structure is changed.
*/

#pragma once
#include <Arduino.h>
#include "ESP32_NOW_Serial.h"
#include "MacAddress.h"
#include <WiFi.h>
#include <initializer_list>
#include <stdint.h>

const uint32_t TIMEOUT_RECV_MS = 200;
const uint32_t TIMEOUT_SEND_MS = 200;
const uint32_t TIMEOUT_RECV_ACK_MS = 200;
constexpr uint32_t TIMEOUT_SEND_ACK_MS = TIMEOUT_RECV_ACK_MS+100;

/////// Packet and data structures///////
enum : uint8_t { MEASUREMENTS = 1, ACK = 2};


typedef struct __attribute__((packed)) {
    unsigned long time; // either milis or micros depending on required resolution
    int16_t  acceleration[3];
    uint8_t battery_percent;
} Measurement;

typedef struct __attribute__((packed)) {
    unsigned int seq;
    uint8_t packet_type;
    uint8_t original_src[6];
    bool send_towards_server; // whether to send down the chain or up the chain.
} PacketHeader;

typedef struct __attribute__((packed)) {
    uint8_t measurement_count; // we shouldnt ever need more than a byte to describe this
} MeasurementAuxInfo;

static constexpr size_t HEADER_BYTES = sizeof(PacketHeader);
static constexpr size_t AUX_INFO_BYTES_MEASUREMENTS = sizeof(MeasurementAuxInfo);
static constexpr size_t MAX_MEASUREMENTS_PER_PACKET = (ESP_NOW_MAX_DATA_LEN - HEADER_BYTES - AUX_INFO_BYTES_MEASUREMENTS) / sizeof(Measurement); // automatically calculates the amount of payloads each packet can handle (with header)
static constexpr size_t MAX_MEASUREMENTS_PER_PACKET_RAW = (ESP_NOW_MAX_DATA_LEN) / sizeof(Measurement); // automatically calculates the amount of payloads each packet can handle (without header)

typedef struct __attribute__((packed)) {
    PacketHeader header; // we shouldnt ever need more than a byte to describe this
    MeasurementAuxInfo aux_info;
    Measurement measurements[MAX_MEASUREMENTS_PER_PACKET];
} MeasurementPacket;

typedef struct __attribute__((packed)) {
    PacketHeader header; // we shouldnt ever need more than a byte to describe this
    unsigned int seq; // sequence number to acknowledge
} ACKPacket;

static constexpr size_t MEASUREMENT_PACKET_SIZE = sizeof(MeasurementPacket);

/////// Data stracture of packet received ///////
struct RxItem { 
    uint8_t src_mac[6]; 
    int8_t rssi; 
    uint8_t data[250]; // accepts max possible data
};



/////// Sendint object ///////
#define MAX_DEVICES 16 // max devices we allow

class DeviceToDeviceComms
{
private:
    static inline uint8_t _this_mac[6] = {0};
    static inline uint8_t _devices_connected = 2;
    static inline unsigned int seq = 0;
public:
    // technically better if these were private but nah thats annoying
    static volatile inline unsigned int ack_seq = 0;
    static volatile inline int ack_sends_in_flight = 0;

    static const uint8_t* get_this_mac();

    // initialization function
    static bool begin();

    /// @param p message of Measurement type
    /// @param receiverMac Mac address of the receiver given in an array of length 6 with `uint8_t` type bytes
    /// @return true if the receiving end PHY acked, false if error occured and operation failed.
    static bool send_to(const Measurement& p, const uint8_t* receiverMac);

    /// @param p Pointer to first measurement in array
    /// @param count Amount of paylaods to send
    /// @param receiverMac The mac address of the device we are sending to.
    /// @return true if the receiving end PHY acked, false if error occured and operation failed.
    static bool send_to(const Measurement* p, const size_t count, const uint8_t* receiverMac);

    /// @brief Absolutely no fail-safes are in-place for this function so be careful when using. Even if using this function please use a packet header, the first few bytes WILL be interpreted as a packet header.
    /// @param data The start of the array of data to be sent
    /// @param len The amount of bytes to send, MUST BE SMALLER THAN ESP_NOW_MAX_DATA_LEN.
    /// @param mac The mac address to send to
    /// @return true if the receiving end PHY acked, false if error occured and operation failed.
    static bool send_raw(const uint8_t* data, size_t len, const uint8_t* mac, unsigned long timeout = TIMEOUT_SEND_MS);

    // convenience function allows inserting lists of payloads directly
    static bool send_to(std::initializer_list<Measurement> payloads, const uint8_t* receiverMac);

    /// @brief Necessary for passing packets along. Note that the packet wont be updated at all, not even seq.
    static bool send_to(MeasurementPacket packet, int packet_length, const uint8_t* mac);

    /// @brief Simply sends an ack packet to a mac address.
    /// @param seq The packet getting acknowledged
    /// @param receiverMac The receivers mac
    /// @return Whether the packet got accepted by receivers radio
    static bool send_ack(const unsigned int seq, const uint8_t* receiverMac);

    static bool recv_ack(const unsigned int seq, const unsigned int timeout);

    /// @brief 
    /// @param output_array A reference to the array which gets the payload
    /// @return true on successfull, false otherwise
    static bool recv(RxItem* output_item);

    /// @brief Simply adds the device to the communication list
    /// @param mac The mac address of the device to register
    /// @param freeze_on_fail Whether the program should halt when an error occurs
    /// @return returns true if operation succeeded or device was already in registered mac list, returns false if an error occured.
    static bool register_device(const uint8_t mac[6], bool freeze_on_fail = true);

    /// @brief Simply returns a boolean stating whether a mac address has already been registered
    /// @param mac The mac address to be tested
    /// @return bool
    static bool is_registered(const uint8_t mac[6]);

    // Gets the private variable _devices_connected.
    static uint8_t get_amount_devices_connect();

    // Returns the amount of messages waiting in the queue.
    static uint8_t messages_waiting();

    // Returns true if there are any messages waiting in the queue, false otherwise.
    static bool has_message();
};

//////////////////////////////////// CALLBACKS ////////////////////////////////////
void onSent(const wifi_tx_info_t *info, esp_now_send_status_t status);
void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len);

//////////////////////////////////// EXTRA FUNCTIONS ////////////////////////////////////
void print_mac(const uint8_t *mac, bool line_end = true);
void print_packet(const MeasurementPacket &p);
void print_measurement(const Measurement &p);
bool validate_measurement_packet(const MeasurementPacket& packet, const int len);
void send_ack_nonblocking(unsigned int acked_seq, const uint8_t* dst);
int get_length_measurement_packet(MeasurementPacket p);