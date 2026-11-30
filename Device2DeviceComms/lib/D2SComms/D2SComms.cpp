#include <Arduino.h>
#include "D2SComms.h"

//////////////////////////////////////////////////////////////////////////// Variables ////////////////////////////////////////////////////////////////////////////

static QueueHandle_t sending_queue;


//////////////////////////////////////////////////////////////////////////// Main class functions ////////////////////////////////////////////////////////////////////////////

void DeviceToServerComms::begin(const uint8_t (&wing_devices)[][6], uint8_t devices_on_wing) {
    _D2DComms.begin();

    if (devices_on_wing > MAX_DEVICES_PER_WING) {
        Serial.printf("ERROR: More devices on wing than possible: %u, max is %u\n", devices_on_wing, MAX_DEVICES_PER_WING);
        while(1) {digitalWrite(LED_PIN, HIGH); delay(100); digitalWrite(LED_PIN, LOW); delay(100);}
    } else {
        memcpy(_wing_devices, wing_devices, devices_on_wing*6);
        _devices_on_wing = devices_on_wing;
    }

    for(size_t i = 0; i < devices_on_wing; i++) {
        DeviceToDeviceComms::register_device((uint8_t*)(wing_devices[i]), true);
    }

    WiFi.macAddress(_this_mac);

    _self_index_on_wing = mac_index_in_list(wing_devices, devices_on_wing, _this_mac);
    if (_self_index_on_wing < 0) {
        Serial.println("ERROR: Self was not included on wing!");
        while(1) {digitalWrite(LED_PIN, HIGH); delay(100); digitalWrite(LED_PIN, LOW); delay(100);}
    }

    sending_queue = xQueueCreate(32, sizeof(MeasurementPacket)); // Might need a larger buffer
    if (sending_queue == NULL) { // if queue cant be created
        Serial.println("ERROR: could not create sending_queue (out of heap)");
        while (1) { digitalWrite(LED_PIN, HIGH); delay(100); digitalWrite(LED_PIN, LOW); delay(100); }
    }

}

void DeviceToServerComms::send_received_measurements_to_sending_queue() {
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
    if(_self_index_on_wing == 0) {
        Serial.println("ERROR: trying to pass on message, but you are server");
        delay(1000);
        return false;
    }

    int path_index = _self_index_on_wing-1;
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

bool DeviceToServerComms::add_to_queue(MeasurementPacket& measurement) { /// <--------------------------------------------------------------------- so that i remember i needed to check this
    if (!validate_measurement_packet(measurement, get_length_measurement_packet(measurement))) {return false;};
    return xQueueSend(sending_queue, &measurement, pdMS_TO_TICKS(TIMEOUT_RECV_MS)) == pdTRUE;
}

bool DeviceToServerComms::add_to_queue(Measurement& measurement) { /// <--------------------------------------------------------------------- so that i remember i needed to check this
    MeasurementPacket packet;
    _D2DComms.create_measurement_packet(measurement,1,packet);
    if (!validate_measurement_packet(packet, get_length_measurement_packet(packet))) {return false;};
    return xQueueSend(sending_queue, &packet, pdMS_TO_TICKS(TIMEOUT_RECV_MS)) == pdTRUE;
}

/// @brief Sends received messages to queue and then sends all messages
/// @return 
bool DeviceToServerComms::sendall() {
    send_received_measurements_to_sending_queue();
    return send_messages_in_queue();
}

//////////////// Extra functions ////////////////
int mac_index_in_list(const uint8_t (&list)[][6], int len, const uint8_t *mac) {
    for (int i = 0; i < len; i++) {
        if (memcmp(list[i], mac, 6) == 0) {
            return i;
        }
    }
    return -1;
}

