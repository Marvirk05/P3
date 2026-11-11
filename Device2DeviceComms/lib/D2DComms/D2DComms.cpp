// Device to Device communication
#include <arduino.h>
#include "D2DComms.h"

DeviceToDeviceComms::DeviceToDeviceComms(const uint8_t *mac) {
        memcpy(_this_mac, mac, 6);
}

bool DeviceToDeviceComms::send_to(const String& message, ESP_NOW_Serial_Class receiver) {
    Serial.printf("sending: %s", message);
    for(int i = 0; i < message.length(); i++) {
        while(receiver.availableForWrite()) {
            receiver.write(message[i]);
        }
    }
    return true;
}

bool DeviceToDeviceComms::is_registered(uint8_t mac[6]) {
    for(int i = 0; i < _devices_connected; i++) {
        if (memcmp(mac,registered_macs[i], 6)) {
            return true;
        }
        return false;
    }
}

bool DeviceToDeviceComms::register_device(uint8_t mac[6], bool freeze_on_fail = true) {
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
    }
}

bool DeviceToDeviceComms::receive_from(const int timeout, int& output_array) {
    
}
