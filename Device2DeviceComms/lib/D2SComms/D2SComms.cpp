#include <Arduino.h>
#include <esp_sleep.h>
#include <esp_task_wdt.h>
#include "D2SComms.h"

// honestly would probably have been better if i just used void* instead of uint8_t*

//////////////////////////////////////////////////////////////////////////// Variables ////////////////////////////////////////////////////////////////////////////

constexpr size_t MAX_SLEEP_PACKETS = 16;
static RTC_DATA_ATTR MeasurementPacket sleep_packets[MAX_SLEEP_PACKETS];
static RTC_DATA_ATTR size_t sleep_count = 0;

static bool queue_for_forwarding(const MeasurementPacket &packet, unsigned wait_ticks) {
    RxItem item = {};
    memcpy(item.src_mac, packet.header.original_src, sizeof(item.src_mac));
    memcpy(item.data, &packet, get_length_measurement_packet(packet));
    return xQueueSend(DeviceToDeviceComms::rxACKEDQueue, &item, wait_ticks) == pdTRUE;
}

//////////////////////////////////////////////////////////////////////////// Main class functions ////////////////////////////////////////////////////////////////////////////

void DeviceToServerComms::begin(const uint8_t (*full_device_mac_list)[6], uint8_t full_device_mac_list_len, const uint8_t (*wing_devices)[6], uint8_t devices_on_wing) {
    if (devices_on_wing > MAX_DEVICES_PER_WING) {
        Serial.printf("ERROR: More devices on wing than possible: %u, max is %u\n", devices_on_wing, MAX_DEVICES_PER_WING);
        while(1) {digitalWrite(LED_PIN, HIGH); delay(100); digitalWrite(LED_PIN, LOW); delay(100);}
    } else {
        memcpy(_wing_devices, wing_devices, devices_on_wing*6);
        _devices_on_wing = devices_on_wing;
    }

    WiFi.macAddress(_this_mac);

    int device_nr_int = mac_index_in_list(full_device_mac_list, full_device_mac_list_len, _this_mac);
    if (device_nr_int < 0) {
        Serial.println("ERROR: Self was not included on device list");
        while(1) {digitalWrite(LED_PIN, HIGH); delay(100); digitalWrite(LED_PIN, LOW); delay(100);}
    }
    else {
        _device_nr = device_nr_int;
        _D2DComms.set_device_nr(_device_nr);
    }

    _self_index_on_wing = mac_index_in_list(wing_devices, devices_on_wing, _this_mac);
    if (_self_index_on_wing < 0) {
        Serial.println("ERROR: Self was not included on wing!");
        while(1) {digitalWrite(LED_PIN, HIGH); delay(100); digitalWrite(LED_PIN, LOW); delay(100);}
    }
    if (_self_index_on_wing == 0) {is_server = true;} else {is_server = false;}

    {
        std::lock_guard<std::mutex> lock(DeviceToDeviceComms::recv_lock);
        _D2DComms.begin(is_server ? 32 : MAX_SLEEP_PACKETS);
        if (!is_server && esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) {
            for (size_t i = 0; i < sleep_count; ++i) {
                queue_for_forwarding(sleep_packets[i], 0);
            }
        }
        sleep_count = 0;
    }
    if (is_server) {
        for(size_t i = 0; i < full_device_mac_list_len; i++) {
        DeviceToDeviceComms::register_device((uint8_t*)(full_device_mac_list[i]), true); // the server must be able to send and receive from all devices
    }
    } else {
        for(size_t i = 0; i < devices_on_wing; i++) {
        DeviceToDeviceComms::register_device((uint8_t*)(wing_devices[i]), true); // a non server node must only be able to communicate along the wing.
    }
    }

}

bool DeviceToServerComms::send_messages_in_queue() {
    if (is_server || _self_index_on_wing <= 0) return false;
    int hop = _self_index_on_wing - 1;
    RxItem item;
    // Bound this pass even if other sensors are still adding packets.
    for (size_t n = _D2DComms.messages_waiting(); n > 0; --n) {
        if (xQueuePeek(_D2DComms.rxACKEDQueue, &item, 0) != pdTRUE) return false;
        const auto &packet = *reinterpret_cast<const MeasurementPacket *>(item.data);
        int length = get_length_measurement_packet(packet);
        if (validate_measurement_packet(packet, length)) {
            bool sent = false;
            while (hop >= 0 && !sent) {
                for (int attempt = 0; attempt < SEND_ATTEMPTS_BEFORE_GIVING_UP_PATH && !sent; ++attempt) {
                    sent = _D2DComms.send_to(packet, length, _wing_devices[hop]);
                }
                if (!sent) --hop;  // Index 0 is the always-awake gateway.
            }
            if (!sent) return false;  // Keep the original packet and sequence for the next try.
        }
        xQueueReceive(_D2DComms.rxACKEDQueue, &item, 0);
        if (esp_task_wdt_status(nullptr) == ESP_OK) esp_task_wdt_reset();
    }
    return true;
}

bool DeviceToServerComms::add_to_queue(MeasurementPacket& packet) {
    if (is_server || !validate_measurement_packet(packet, get_length_measurement_packet(packet))) return false;
    return queue_for_forwarding(packet, pdMS_TO_TICKS(TIMEOUT_RECV_MS));
}

bool DeviceToServerComms::add_to_queue(Measurement& measurement) {
    if (is_server) return false;
    MeasurementPacket packet = {};
    return _D2DComms.create_measurement_packet(measurement, 1, packet) && add_to_queue(packet);
}

bool DeviceToServerComms::sendall() {
    return send_messages_in_queue();
}

bool DeviceToServerComms::prepare_for_sleep() {
    if (is_server) return false;
    std::lock_guard<std::mutex> lock(DeviceToDeviceComms::recv_lock);
    DeviceToDeviceComms::accepting_measurements = false;
    sleep_count = 0;
    RxItem item;
    while (xQueueReceive(_D2DComms.rxACKEDQueue, &item, 0) == pdTRUE) {
        memcpy(&sleep_packets[sleep_count++], item.data, sizeof(MeasurementPacket));
    }
    return true;
}

bool DeviceToServerComms::send_received_to_recv_buffer() {
    if (!is_server) {Serial.println("You are not server, you should not receive"); return false;}
    size_t max_space_for_measurements = recv_buffer.get_element_count()-recv_buffer.get_unread_count();
    size_t available_packet_count = _D2DComms.messages_waiting();
    RxItem it;
    uint8_t measurements_in_packet;
    bool added_any_measurements_to_buffer = false;
    while(max_space_for_measurements && available_packet_count) { // i dont like it but i dont know the amount of measurements in a packet i get from recv before i have removed it from queue.
        if (xQueuePeek(_D2DComms.rxACKEDQueue, &it, pdMS_TO_TICKS(TIMEOUT_RECV_MS)) == pdTRUE) {
            available_packet_count--;

            // remember that each packet contains multiple measurements
            MeasurementPacket* packet = ((MeasurementPacket*)it.data);
            measurements_in_packet = packet->aux_info.measurement_count;
            if (measurements_in_packet > MAX_MEASUREMENTS_PER_PACKET || measurements_in_packet < 1) {xQueueReceive(_D2DComms.rxACKEDQueue, &it, pdMS_TO_TICKS(TIMEOUT_RECV_MS)); Serial.println("Dropping bad packet"); continue;}

            if (measurements_in_packet > max_space_for_measurements) {break;}
            max_space_for_measurements -= measurements_in_packet;

            for(uint8_t i = 0; i < measurements_in_packet; i++) {
                ReceivedMeasurement received = {packet->measurements[i], packet->header.seq, i, {}};
                memcpy(received.source_mac, packet->header.original_src, sizeof(received.source_mac));
                recv_buffer.write((const uint8_t*)&received);
                added_any_measurements_to_buffer = true;
            }
            if (xQueueReceive(_D2DComms.rxACKEDQueue, &it, pdMS_TO_TICKS(TIMEOUT_RECV_MS)) != pdTRUE) {Serial.println("Error occured when trying to remove elemenet from rxACKEDQueue."); break;} // will create duplicate if this fails
        } else {
            break; //if an error occurs probably better to just stop the loop here
        }
    }
    return added_any_measurements_to_buffer;
}

bool DeviceToServerComms::recv(ReceivedMeasurement &out) {
    if (!is_server) return false;
    if (!recv_buffer.get_unread_count() && !send_received_to_recv_buffer()) return false;
    return recv_buffer.read_oldest_unread_element((uint8_t*)&out);
}

int DeviceToServerComms::recv(Measurement* output_array, int output_array_max_measurements) {
    ReceivedMeasurement received;
    int count = 0;
    while (count < output_array_max_measurements && recv(received)) {
        output_array[count++] = received.measurement;
    }
    return count;
}

//////////////// Extra functions ////////////////
int mac_index_in_list(const uint8_t (*list)[6], int len, const uint8_t *mac) {
    for (int i = 0; i < len; i++) {
        if (memcmp(list[i], mac, 6) == 0) {
            return i;
        }
    }
    return -1;
}

