#include <Arduino.h>
#include "D2SComms.h"

// honestly would probably have been better if i just used void* instead of uint8_t*

//////////////////////////////////////////////////////////////////////////// Variables ////////////////////////////////////////////////////////////////////////////

static QueueHandle_t sending_queue;

//////////////////////////////////////////////////////////////////////////// Main class functions ////////////////////////////////////////////////////////////////////////////

void DeviceToServerComms::begin(const uint8_t (*full_device_mac_list)[6], uint8_t full_device_mac_list_len, const uint8_t (*wing_devices)[6], uint8_t devices_on_wing) {
    _D2DComms.begin();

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

    if (is_server) {
        for(size_t i = 0; i < full_device_mac_list_len; i++) {
        DeviceToDeviceComms::register_device((uint8_t*)(full_device_mac_list[i]), true); // the server must be able to send and receive from all devices
    }
    } else {
        for(size_t i = 0; i < devices_on_wing; i++) {
        DeviceToDeviceComms::register_device((uint8_t*)(wing_devices[i]), true); // a non server node must only be able to communicate along the wing.
    }
    }

    sending_queue = xQueueCreate(32, sizeof(MeasurementPacket)); // Might need a larger buffer
    if (sending_queue == NULL) { // if queue cant be created
        Serial.println("ERROR: could not create sending_queue (out of heap)");
        while (1) { digitalWrite(LED_PIN, HIGH); delay(100); digitalWrite(LED_PIN, LOW); delay(100); }
    }

}

void DeviceToServerComms::send_received_measurements_to_sending_queue() {
    if (is_server) {Serial.println("Cannot send as server"); return;}
    int packets_waiting = _D2DComms.messages_waiting();
    RxItem it;
    for(int i = 0; i < packets_waiting; i++) {
        if (uxQueueSpacesAvailable(sending_queue) == 0) {Serial.println("sending_queue full cant add more messages"); return;}
        if (_D2DComms.recv(&it)) {
            while (xQueueSend(sending_queue, it.data, pdMS_TO_TICKS(TIMEOUT_RECV_MS)) == pdFALSE) {Serial.println("Failed to add to sending_queue");} // might cause a deadlock but we cant risk dropping a packet.
        }
    }
}


bool DeviceToServerComms::send_messages_in_queue() { // <---------------- should i make it so that when this function is called it runs in a seperate task?
    if (is_server) {Serial.println("Cannot send as server"); return false;}
    if(_self_index_on_wing == 0) {
        Serial.println("ERROR: trying to pass on message, but you are server");
        delay(1000);
        return false;
    }

    int path_index = _self_index_on_wing-1; // only set at start so all subsequent packets in the queue travel along a new path if one path fails. (until this function is executed again)
    bool succeded = false;
    MeasurementPacket packet;

    while(xQueuePeek(sending_queue, &packet, 0) == pdTRUE) {
        if (!validate_measurement_packet(packet,get_length_measurement_packet(packet))) {xQueueReceive(sending_queue, &packet, pdMS_TO_TICKS(50)); continue;}; // if packet is invalid remove and continue i PRAY no invalid packets get through
        ////////// SENDING //////////
        for(uint8_t attempts = 0; attempts < SEND_ATTEMPTS_BEFORE_GIVING_UP_PATH; attempts++) {
            if (!_D2DComms.send_to(packet, get_length_measurement_packet(packet), _wing_devices[path_index])) {succeded = false; continue;} 
            else {succeded = true; break;}
        }

        ////////// ERROR HANDLING //////////
        if(!succeded && path_index > max(_self_index_on_wing-PATH_TRIES_BEFORE_GIVING_UP, 0)) { // if other paths are available
            path_index--;
            continue;
        }

        ////////// TERMINATION //////////
        if(!succeded) {return false;}  // if failed despite trying multiple paths just give up
        else {xQueueReceive(sending_queue, &packet, pdMS_TO_TICKS(50));} // remove packet from queue now that it has been sent
    }
    return true;
}

bool DeviceToServerComms::add_to_queue(MeasurementPacket& measurement) {
    if (is_server) {Serial.println("Cannot send as server"); return false;}
    if (!validate_measurement_packet(measurement, get_length_measurement_packet(measurement))) {return false;};
    return xQueueSend(sending_queue, &measurement, pdMS_TO_TICKS(TIMEOUT_RECV_MS)) == pdTRUE;
}

bool DeviceToServerComms::add_to_queue(Measurement& measurement) {
    if (is_server) {Serial.println("Cannot send as server"); return false;}
    MeasurementPacket packet;
    _D2DComms.create_measurement_packet(measurement,1,packet);
    if (!validate_measurement_packet(packet, get_length_measurement_packet(packet))) {return false;};
    return xQueueSend(sending_queue, &packet, pdMS_TO_TICKS(TIMEOUT_RECV_MS)) == pdTRUE;
}

/// @brief Sends received messages to queue and then sends all messages
/// @return whether all packets were send successfully
bool DeviceToServerComms::sendall() {
    if (is_server) {Serial.println("Cannot send as server"); return false;}
    send_received_measurements_to_sending_queue();
    return send_messages_in_queue();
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
                recv_buffer.write((uint8_t*)&(packet->measurements[i]));
                added_any_measurements_to_buffer = true;
            }
            if (xQueueReceive(_D2DComms.rxACKEDQueue, &it, pdMS_TO_TICKS(TIMEOUT_RECV_MS)) != pdTRUE) {Serial.println("Error occured when trying to remove elemenet from rxACKEDQueue."); break;} // will create duplicate if this fails
        } else {
            break; //if an error occurs probably better to just stop the loop here
        }
    }
    return added_any_measurements_to_buffer;
}

int DeviceToServerComms::recv(Measurement* output_array, int output_array_max_measurements) {
    if (!is_server) {Serial.println("You are not server, you should not receive (maybe you meant to use D2DComms recv?)"); return 0;}
    if(output_array_max_measurements <= 0) {Serial.println("Given 0 or negative max length"); return 0;}
    size_t index = 0;
    size_t measurements_sent_to_output = 0;
    while (measurements_sent_to_output < output_array_max_measurements) {
        if (recv_buffer.get_unread_count() == 0) {if (!send_received_to_recv_buffer()) {break;}} // no more packets to receive
        if (!recv_buffer.read_oldest_unread_element((uint8_t*)&output_array[index])) {break;};
        measurements_sent_to_output++;
        index++;
    }
    
    return measurements_sent_to_output;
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

