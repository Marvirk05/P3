#pragma once
#include <Arduino.h>
#include "D2DComms.h"

#define MAX_DEVICES_PER_WING 5
#define SEND_ATTEMPTS_BEFORE_GIVING_UP_PATH 3

/// @brief Server must be able to handle duplicate packets. Can lose packets due to no cascading ACK. If device A sends to Device B and B crashes after sending an ACK to A, then the packet is lost.
class DeviceToServerComms
{
private:
    DeviceToDeviceComms _D2DComms = DeviceToDeviceComms();
    uint8_t _wing_devices[MAX_DEVICES_PER_WING][6]; // allow a maximum of 5 devices on a wing
    uint8_t _devices_on_wing = 0;
    int8_t _self_index_on_wing;
    uint8_t _this_mac[6];

    /// @brief Send received Measurement packets to recv_buffer
    /// @return returns whether any items were sent to recv_buffer
    bool send_received_to_recv_buffer();
    cyclic_array recv_buffer{MAX_MEASUREMENTS_PER_PACKET*2, sizeof(ReceivedMeasurement)};
public:
    static inline bool is_server; // technically better with getters/setters because this should not be overwritten by accident
    uint8_t _device_nr; // better with getter/setters but eh
    /// @brief The function to initialize DeviceToServerComms.
    /// @param full_device_mac_list Pointer to the first element of the list containing all mac addresses in prioritized order: Server, wing_1_devices, server, wing_2_devices where wing_1_devices could be 3 mac addresses that are also in prioritized order.
    /// @param full_device_mac_list_len The length of the list containing all mac addresses.
    /// @param wing_devices The start of the subarray of `full_device_mac_list` of which this device is a part of (must include server). All mac addresses on the wing must be in ascending prioritized order, index 0 must be the server (lowest priority), and index -1 must be the device farthest from the server (highest priority).
    /// @param devices_on_wing The amount of devices on wing (including server and self)
    void begin(const uint8_t (*full_device_mac_list)[6], uint8_t full_device_mac_list_len, const uint8_t (*wing_devices)[6], uint8_t devices_on_wing);

    /// @return False if even one packet fails to send, true otherwise 
    bool send_messages_in_queue();

    /// @brief use this one
    /// @return returns whether succeeded
    bool sendall();

    /// Save pending packets in RTC memory and stop accepting new ones until wake.
    /// The sensor queue and RTC buffer have the same capacity.
    bool prepare_for_sleep();

    bool add_to_queue(MeasurementPacket& measurement);
    bool add_to_queue(Measurement& measurement);

    ///@brief Function to send received messages to an output array. OVERWRITES EXISTING VALUES IN ARRAY.
    ///@param output_array The array that should hold the received measurements
    ///@param output_array_max_measurements The max amount of elements that can be sent to the output_array at a time
    ///@return Returns amount of Measurements added to output_array
    int recv(Measurement* output_array, int output_array_max_measurements);
    bool recv(ReceivedMeasurement &output);
};

//////////////////////////////////// EXTRA FUNCTIONS ////////////////////////////////////

///@brief Finds index of a mac address in a list of mac addresses.
///@return returns index of an item if it is in the list otherwise it returns -1 to signify its not in the list
int mac_index_in_list(const uint8_t (*list)[6], int len, const uint8_t *mac);