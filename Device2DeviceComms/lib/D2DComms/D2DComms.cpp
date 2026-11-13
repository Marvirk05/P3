// Device to Device communication
#include <Arduino.h>
#include "D2DComms.h"

const uint32_t TIMEOUT_MS = 200;

volatile bool sendDone = false, sendOk = false;
void onSent(const wifi_tx_info_t *info, esp_now_send_status_t status);

////////////////////////////////////// INITIALIZATION //////////////////////////////////////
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
    return true;
}
 
////////////////////////////////////// REGISTRATION //////////////////////////////////////
/// @brief Simply returns a boolean stating whether a mac address has already been registered
/// @param mac The mac address to be tested
/// @return bool
bool DeviceToDeviceComms::is_registered(uint8_t mac[6]) {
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
bool DeviceToDeviceComms::register_device(uint8_t *mac, bool freeze_on_fail) {
    if (is_registered(mac)) {Serial.println("Trying to register already existing peer"); return true;} // if device already exists
    if (_devices_connected >= MAX_DEVICES) { Serial.println("Too many devices"); return false; } // if we have too many devices
    esp_now_peer_info_t peer = {};
    peer.channel = 0;                 // 0 = use the current channel
    peer.ifidx   = WIFI_IF_STA;
    peer.encrypt = false;
    memcpy(registered_macs[_devices_connected], mac, 6);
    memcpy(peer.peer_addr, mac, 6);
    esp_err_t error_code = esp_now_add_peer(&peer);
    if (error_code != ESP_OK) { 
        Serial.printf("add_peer failed! with error: %s \n", esp_err_to_name(error_code)); 
        if (freeze_on_fail) {
            while (true) delay(1000); 
        }
        return false;
    } else {
        _devices_connected += 1;
        return true;
    }
}

////////////////////////////////////// SEND/RECEIVE //////////////////////////////////////
bool DeviceToDeviceComms::receive_from(const int timeout, int& output_array) {
    return false;
}

/// @brief 
/// @param p message of payload type
/// @param receiverMac Mac address of the receiver given in an array of length 6 with `uint8_t` type bytes
/// @return 
bool DeviceToDeviceComms::send_to(Payload p, uint8_t* receiverMac) {
    // checking if device is registered
    if (!is_registered(receiverMac)) {
        Serial.print("Mac has not been registered before: ");
        for(int i = 0; i < 6; i++) {Serial.print(receiverMac[i]); if(i != 5) {Serial.print(":");} else {Serial.print("\n");}} // just prints mac
        Serial.println("Automatically registering mac");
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

////////////////////////////////////// CALLBACKS //////////////////////////////////////
void onSent(const wifi_tx_info_t *info, esp_now_send_status_t status) {
    sendOk = (status == ESP_NOW_SEND_SUCCESS);
    sendDone = true;
}