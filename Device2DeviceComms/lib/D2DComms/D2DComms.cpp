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

bool DeviceToDeviceComms::registered(uint8_t mac[6], bool automatically_register) {

}

bool DeviceToDeviceComms::register_device(uint8_t mac[6]) {
    esp_now_peer_info_t peer = {};
    peer.channel = 0;                 // 0 = use the current channel
    peer.ifidx   = WIFI_IF_STA;
    peer.encrypt = false;
    memcpy(registered_macs[_devices_connected], mac, 6);
    memcpy(peer.peer_addr, mac, 6);
    if (esp_now_add_peer(&peer) != ESP_OK) { Serial.println("add_peer failed"); while (true) delay(1000); }
}

bool DeviceToDeviceComms::receive_from(const int timeout, int& output_array) {
    
}