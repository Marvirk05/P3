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
bool DeviceToDeviceComms::is_registered(const uint8_t mac[6]) {
    for(int i = 0; i < _devices_connected; i++) {
        if (memcmp(mac,registered_macs[i], 6) == 0) {
            return true;
        }
    }
    return false;
}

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
void DeviceToDeviceComms::recv(const int timeout, RxItem* output_item) {
    RxItem it;
    if (xQueueReceive(rxQueue, &it, pdMS_TO_TICKS(timeout)) == pdTRUE) {
        print_mac(it.src_mac, false);
        Serial.printf(" - received: seq=%lu data1=%u data2=%u rssi=%d dBm\n", (unsigned long)it.data.seq, it.data.data1, it.data.data2, it.rssi);
    }
    memcpy(output_item,&it, sizeof(RxItem));
}

bool DeviceToDeviceComms::send_to(const Payload& p, const uint8_t* receiverMac) {
    return send_to(&p, 1, receiverMac);
}

bool DeviceToDeviceComms::send_to(std::initializer_list<Payload> list, const uint8_t* mac) {
    return send_to(list.begin(), list.size(), mac);
}

bool DeviceToDeviceComms::send_to(const Payload* payloads, const size_t count, const uint8_t* receiverMac) {
    if(count == 0) {return true;} // lets say nothing went wrong
    // checking if device is self
    if(memcmp(receiverMac, _this_mac,6) == 0 ) {// if we are trying to send to self
        Serial.println("Warning: Attempted to send message to self, cancelled operation.");
        return true; // lets say nothing went wrong
    }
    // checking if device is registered
    if (!is_registered(receiverMac)) {
        Serial.print("Mac has not been registered before: ");
        print_mac(receiverMac);
        Serial.println("Automatically registering mac and proceeding");
        register_device(receiverMac, true);
    }

    // the actual sending
    // divide data into packets with a maximum amount of payloads per packet specified by MAX_PAYLOADS_PER_PACKET
    for (size_t offset = 0; offset < count; offset += MAX_PAYLOADS_PER_PACKET) {
        size_t packets_sent_this_frame = min(count - offset, MAX_PAYLOADS_PER_PACKET); // n is the 
        if (!send_raw((const uint8_t*)(payloads + offset), packets_sent_this_frame * sizeof(Payload), receiverMac)) {
            return false; // stop at first failure and return false
        }
    }
    return true; // all packets were sent successfully
}

bool DeviceToDeviceComms::send_raw(const uint8_t* data, size_t len, const uint8_t* mac) {
    sendDone = false;
    sendOk = false;
    esp_err_t err = esp_now_send(mac, data, len);
    if (err != ESP_OK) {
        Serial.printf("esp_now_send failed with error: %s\n", esp_err_to_name(err));
        return false;
    }
    uint32_t start = millis();
    while (!sendDone && millis() - start < TIMEOUT_MS) delay(1);
    Serial.printf("%i Bytes %s\n", len, sendOk ? "acked" : "NOT acked");
    return sendDone && sendOk;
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