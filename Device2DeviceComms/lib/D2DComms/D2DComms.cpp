// Device to Device communication
#include <Arduino.h>
#include "D2DComms.h"

const uint32_t TIMEOUT_MS = 200;

volatile bool sendDone = false, sendOk = false;
void onSent(const wifi_tx_info_t *info, esp_now_send_status_t status);
void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len);
QueueHandle_t rxQueue;
void print_mac(const uint8_t *mac, bool line_end = true);

//////////////////////////////////////////////////////////////////////////// INITIALIZATION ////////////////////////////////////////////////////////////////////////////
bool DeviceToDeviceComms::begin() {
    Serial.println("Only one DeviceToDeviceComms object should exist, if this message is repeated there are multiple");
    if (!WiFi.STA.started()) {
        Serial.println("WiFi has not been initiated!");
        while (true) {
            Serial.println("WiFi has not been initiated!");
            delay(1000);
        }
    }

    WiFi.macAddress(_this_mac);

    if (esp_now_init() != ESP_OK) { Serial.println("esp_now_init failed"); while (true) delay(1000); }
    esp_now_register_send_cb(onSent);
    esp_now_register_recv_cb(onRecv);

    rxQueue = xQueueCreate(16000, sizeof(RxItem));

    return true;
}
 
//////////////////////////////////////////////////////////////////////////// REGISTRATION ////////////////////////////////////////////////////////////////////////////
/// @brief Simply returns a boolean stating whether a mac address has already been registered
/// @param mac The mac address to be tested
/// @return bool
bool DeviceToDeviceComms::is_registered(const uint8_t mac[6]) {
    for(int i = 0; i < _devices_connected; i++) {
        if (memcmp(mac,registered_macs[i], 6) == 0) {
            return true;
        }
    }
    return false;
}

/// @brief Simply adds the device to the communication list
/// @param mac The mac address of the device to register
/// @param freeze_on_fail Whether the program should halt when an error occurs
/// @return returns true if operation succeeded or device was already in registered mac list, returns false if an error occured.
bool DeviceToDeviceComms::register_device(const uint8_t *mac, bool freeze_on_fail) {
    if (is_registered(mac)) {Serial.print("Trying to register already existing peer: "); print_mac(mac); return true;} // if device already exists (lets pretend nothing went wrong and return true)
    if (_devices_connected >= MAX_DEVICES) { Serial.print("Too many devices, failed to register: "); print_mac(mac); return false; } // if we have too many devices
    esp_now_peer_info_t peer = {};
    peer.channel = 0;                 // 0 = use the current channel
    peer.ifidx   = WIFI_IF_STA;
    peer.encrypt = false;
    memcpy(registered_macs[_devices_connected], mac, 6);
    memcpy(peer.peer_addr, mac, 6);
    esp_err_t error_code = esp_now_add_peer(&peer);
    if (error_code != ESP_OK) { 
        Serial.printf("add_peer failed! with error: %s \nFor mac: ", esp_err_to_name(error_code));
        print_mac(mac);
        if (freeze_on_fail) {
            while (true) delay(1000); 
        }
        return false;
    } else {
        _devices_connected += 1;
        return true;
    }
}

//////////////////////////////////////////////////////////////////////////// SEND/RECEIVE ////////////////////////////////////////////////////////////////////////////

/// @brief 
/// @param timeout 
/// @param output_array A reference to the array which gets the payload
void DeviceToDeviceComms::recv(const int timeout, RxItem* output_item) {
    RxItem it;
    if (xQueueReceive(rxQueue, &it, pdMS_TO_TICKS(timeout)) == pdTRUE) {
        print_mac(it.src_mac, false);
        Serial.printf(" - received: seq=%lu data1=%u data2=%u rssi=%d dBm\n", (unsigned long)it.data.seq, it.data.data1, it.data.data2, it.rssi);
    }
    memcpy(output_item,&it, sizeof(RxItem));
}

/// @param p message of payload type
/// @param receiverMac Mac address of the receiver given in an array of length 6 with `uint8_t` type bytes
/// @return true if no error occured, false if error occured and operation failed.
bool DeviceToDeviceComms::send_to(Payload p, const uint8_t* receiverMac) {
    // checking if device is self
    if(memcmp(receiverMac, _this_mac,6) == 0 ) {// if we are trying to send to self
        Serial.println("Warning: Attempted to send message to self, cancelled operation.");
        return true; // lets pretend nothing went wrong
    }
    // checking if device is registered
    if (!is_registered(receiverMac)) {
        Serial.print("Mac has not been registered before: ");
        print_mac(receiverMac);
        Serial.println("Automatically registering mac and proceeding");
        register_device(receiverMac, true);
    }
    // the actual sending
    sendDone = false;
    sendOk = false;
    esp_err_t err = esp_now_send(receiverMac, (const uint8_t *)&p, sizeof(p));
    if (err == ESP_OK) {
        uint32_t start_send_time = millis();
        while (!sendDone && millis() - start_send_time < TIMEOUT_MS) delay(1);   // wait for the send callback
        Serial.printf("#%lu %s\n", (unsigned long)p.seq, sendOk ? "acked" : "NOT acked");
    } else {
        Serial.printf("esp_now_send failed with error: %s\n", esp_err_to_name(err));
    }
    return sendDone && sendOk; // returns whether the send operation succeeded
}

//////////////////////////////////////////////////////////////////////////// CALLBACKS ////////////////////////////////////////////////////////////////////////////
void onSent(const wifi_tx_info_t *info, esp_now_send_status_t status) {
    sendOk = (status == ESP_NOW_SEND_SUCCESS);
    sendDone = true;
}

void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len != sizeof(Payload)) {Serial.printf("Payload received is of invalid size: %i", sizeof(Payload)); return;}
  RxItem item;
  memcpy(item.src_mac, info->src_addr, 6);
  item.rssi = info->rx_ctrl->rssi;
  memcpy(&item.data, data, sizeof(Payload));
  xQueueSend(rxQueue, &item, 0);
}

//////////////////////////////////////////////////////////////////////////// Extra function ////////////////////////////////////////////////////////////////////////////
uint8_t DeviceToDeviceComms::get_amount_devices_connect() {
    return _devices_connected;
}

uint8_t DeviceToDeviceComms::messages_waiting() {
    return uxQueueMessagesWaiting(rxQueue);
}

bool DeviceToDeviceComms::has_message() {
    return uxQueueMessagesWaiting(rxQueue) > 0;
}

void print_mac(const uint8_t *mac, bool line_end) {
    for(int i = 0; i < 6; i++) {
        Serial.print(mac[i], HEX); 
        if(i != 5) {
            Serial.print(":");
        } else {
            if (line_end) {
                Serial.print("\n");
            }
        }
    }
}