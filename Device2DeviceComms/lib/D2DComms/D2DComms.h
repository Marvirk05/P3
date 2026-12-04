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
#include <shared_mutex> // needed for cyclic list
#include <mutex>
#include <atomic> // to get rid of some compiler warnings


#define LED_PIN 15


//////////// Cyclic arrays ////////////

typedef struct __attribute__((packed)) {
    uint8_t ack_origin[6];
    uint8_t orig_src[6];
    uint32_t  seq;
} ACK_info;
#define ACKS_TO_SAVE_AT_ONE_TIME 8

typedef struct __attribute__((packed)) {
    uint8_t packet_origin[6];
    uint32_t  seq;
} packet_info;
#define PACKETS_TO_SAVE_AT_ONE_TIME 16

//////////// TIMEOUT TIMES ////////////

const uint32_t TIMEOUT_RECV_MS = 200;
const uint32_t TIMEOUT_SEND_MS = 100;
const uint32_t TIMEOUT_RECV_ACK_MS = 50;

/////// Packet and data structures///////
enum : uint8_t { MEASUREMENTS = 1, ACK = 2};

typedef struct __attribute__((packed)) {
    uint32_t time; // either milis or micros depending on required resolution
    float frequency;
    float amplitude;
    uint8_t battery_percent;
    uint8_t device_nr;
} Measurement;



typedef struct __attribute__((packed)) {
    uint32_t seq;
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
constexpr int PACKET_MIN_LEN = HEADER_BYTES + AUX_INFO_BYTES_MEASUREMENTS;

typedef struct __attribute__((packed)) {
    PacketHeader header; // we shouldnt ever need more than a byte to describe this
    MeasurementAuxInfo aux_info;
    Measurement measurements[MAX_MEASUREMENTS_PER_PACKET];
} MeasurementPacket;

typedef struct __attribute__((packed)) {
    PacketHeader header; // we shouldnt ever need more than a byte to describe this
    uint32_t seq; // sequence number to acknowledge
} ACKPacket;

static constexpr size_t MEASUREMENT_PACKET_SIZE = sizeof(MeasurementPacket);

/////// Data stracture of packet received ///////
struct RxItem { 
    uint8_t src_mac[6]; 
    int8_t rssi; 
    uint8_t data[250]; // accepts max possible data
};


/////// CYCLIC ARRAY CLASS ///////
class cyclic_array
{
private:
    std::shared_mutex m;
    size_t _element_size;
    uint8_t* _array;
    size_t _current_head = 0;
    size_t _element_count;
    size_t _read_ptr = 0; // goes from tail to head
    size_t _unread_count = 0;
public:
    /// @brief An array which can be written to infinitely, overwrites old values and holds the last `element_count` elements at a time.
    /// @param element_count Amount of elements the array should be able to hold at once
    /// @param element_size The size of each element
    cyclic_array(size_t element_count, size_t element_size) {
        if(element_count == 0) {Serial.println("Nah i aint letting you make a 0 length array"); element_count = 1;}
        if(element_size == 0) {Serial.println("Nah i aint letting you make 0 length elements"); element_size = 1;}
        _array = (uint8_t*)calloc(element_count, element_size);
        _element_count = element_count;
        _element_size = element_size;
        if(!_array) {
            Serial.println("ERROR: Failed to create cyclic array (out of memory)");
            abort(); // if it fails we reset
        }
    }

    // dissallow setting a cyclic array equal to another
    cyclic_array(const cyclic_array&) = delete;
    cyclic_array& operator=(const cyclic_array&) = delete;

    // shouldnt ever happen but we need to free memory if this object gets destroyed
    ~cyclic_array() { free(_array); }

    /// @brief Function to read what is at each index of the internal array, these are NOT relative to the head.
    /// @param index The index to read at
    /// @param output_buffer MUST BE AT LEAST THE SIZE OF ONE ELEMENT
    void read(size_t index, uint8_t* output_buffer) {
        if (index >= _element_count) {Serial.println("ERROR: index out of array"); delay(10000); return;}
        std::shared_lock lk(m);
        memcpy(output_buffer, _array+index*_element_size, _element_size);
    }

    // Reads the oldest unread element. Returns false if it fails to do so (if there are no more unread elements).
    bool read_oldest_unread_element(uint8_t* output_buffer, bool advance_ptr = true) {
        std::unique_lock lk(m);
        if (_unread_count == 0) {return false;} // cant be read any unread elements if there are none
        memcpy(output_buffer, _array+_read_ptr*_element_size, _element_size);
        _read_ptr = (_read_ptr+advance_ptr)%_element_count;
        if (advance_ptr) _unread_count--;
        return true;
    }

    /// @brief Writes to the head of the cyclic array, data MUST HAVE SIZE OF element_size
    /// @param data Pointer to the start of the data to write
    void write(const uint8_t* data) {
        std::unique_lock lk(m);
        memcpy(_array+_current_head*_element_size, data, _element_size);
        _current_head = (_current_head+1)%_element_count;
        if (_unread_count == _element_count) {  // dont increment _unread_count if max possible unread elements is reached
            _read_ptr = (_read_ptr + 1) % _element_count;
        } else {
            _unread_count++; // new element so it is unread
        }
    }

    /// @brief Checks if an element is in the cyclic array. note if checking for pure 0 data this will return true for first few values.
    /// @param data The element to check for
    /// @return Whether the array contains the element or not
    bool contains(const uint8_t* data) {
        std::shared_lock lk(m);
        for(size_t i = 0; i < _element_count; i++) {
            if (memcmp(data, _array+i*_element_size, _element_size) == 0) {
                return true;
            }
        }
        return false;
    }

    size_t get_unread_count() {
        std::shared_lock lk(m);
        return _unread_count;
    }
    size_t get_element_count() {
        return _element_count;
    }
};


/////// Sendint object ///////
#define MAX_DEVICES 16 // max devices we allow

class DeviceToDeviceComms
{
private:
    static inline uint8_t _this_mac[6] = {0};
    static inline uint8_t _devices_connected = 0;
    static inline uint32_t seq = 0;
    static inline std::mutex sending_lock;
    static inline int device_nr = -1;
public:
    static inline QueueHandle_t rxACKEDQueue = nullptr;

    static inline std::mutex recv_lock; // needs to be public so OnRecv can use it
    static inline cyclic_array ACK_array{ACKS_TO_SAVE_AT_ONE_TIME, sizeof(ACK_info)};
    static inline cyclic_array recv_packet_array{PACKETS_TO_SAVE_AT_ONE_TIME, sizeof(packet_info)};
    
    // technically better if these were private but nah thats annoying
    static inline std::atomic<uint32_t> ack_seq = 0; // the type suppresses compiler warning about ++ and --
    static inline std::atomic<int> ack_sends_in_flight = 0; // the type suppresses compiler warning about ++ and -- 

    static const uint8_t* get_this_mac();

    // initialization function
    static bool begin();

    /// @param p message of Measurement type
    /// @param receiverMac Mac address of the receiver given in an array of length 6 with `uint8_t` type bytes
    /// @return true if the receiving end PHY acked, false if error occured and operation failed.
    static bool send_to(const Measurement& p, const uint8_t* receiverMac);

    // /// @param p Pointer to first measurement in array
    // /// @param count Amount of paylaods to send
    // /// @param receiverMac The mac address of the device we are sending to.
    // /// @return true if the receiving end PHY acked, false if error occured and operation failed.
    // static bool send_to(const Measurement* p, const size_t count, const uint8_t* receiverMac);

    /// @brief Absolutely no fail-safes are in-place for this function so be careful when using. Even if using this function please use a packet header, the first few bytes WILL be interpreted as a packet header.
    /// @param data The start of the array of data to be sent
    /// @param len The amount of bytes to send, MUST BE SMALLER THAN ESP_NOW_MAX_DATA_LEN.
    /// @param mac The mac address to send to
    /// @return true if the receiving end PHY acked, false if error occured and operation failed.
    static bool send_raw(const uint8_t* data, size_t len, const uint8_t* mac, uint32_t timeout = TIMEOUT_SEND_MS);

    // // convenience function allows inserting lists of payloads directly
    // static void send_to(std::initializer_list<Measurement> list, const uint8_t* mac);

    /// @brief Necessary for passing packets along. Note that the packet wont be updated at all, not even seq.
    static bool send_to(const MeasurementPacket& packet, int packet_length, const uint8_t* mac);

    /// @brief Makes a list of measurements into a measurement packet, must be handed less than MAX_MEASUREMENTS_PER_PACKET measurements, and output buffer must be of same size as `MeasurementPacket`. Measurements are assumed to be in the same array, so if more than one measurement is given, this only works with arrays.
    /// @return True if succeeded, false otherwise.
    static bool create_measurement_packet(const Measurement& measurement, size_t measurement_count, MeasurementPacket& output_buffer);

    static bool recv_ack(const uint32_t seq, const uint8_t* orig_src, const uint8_t* from_mac, const uint32_t timeout);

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
    static size_t messages_waiting();

    // Returns true if there are any messages waiting in the queue, false otherwise.
    static bool has_message();

    static int get_device_nr();

    static void set_device_nr(const int new_value);
};

//////////////////////////////////// CALLBACKS ////////////////////////////////////
void onSent(const wifi_tx_info_t *info, esp_now_send_status_t status);
void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len);

//////////////////////////////////// EXTRA FUNCTIONS ////////////////////////////////////
void print_mac(const uint8_t *mac, bool line_end = true);
void print_packet(const MeasurementPacket &p);
void print_measurement(const Measurement &p);
bool validate_measurement_packet(const MeasurementPacket& packet, const int len);
void send_ack_nonblocking(uint32_t acked_seq, const uint8_t* acked_original_src, const uint8_t* dst);
int get_length_measurement_packet(const MeasurementPacket& p);
void create_measurement(const float frequency, const float amplitude, const uint32_t timestamp, const uint8_t battery_percent, void* output);
void hex_dump(const uint8_t* data, const size_t len);