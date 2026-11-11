/*
    ESP-NOW Serial Example - Unicast transmission
    Lucas Saavedra Vaz - 2024
    Send data between two ESP32s using the ESP-NOW protocol in one-to-one (unicast) configuration.
    Note that different MAC addresses are used for different interfaces.
    The devices can be in different modes (AP or Station) and still communicate using ESP-NOW.
    The only requirement is that the devices are on the same Wi-Fi channel.
    Set the peer MAC address according to the device that will receive the data.

    Example setup:
    - Device 1: AP mode with MAC address F6:12:FA:42:B6:E8
                Peer MAC address set to the Station MAC address of Device 2 (F4:12:FA:40:64:4C)
    - Device 2: Station mode with MAC address F4:12:FA:40:64:4C
                Peer MAC address set to the AP MAC address of Device 1 (F6:12:FA:42:B6:E8)

    The device running this sketch will also receive and print data from any device that has its MAC address set as the peer MAC address.
    To properly visualize the data being sent, set the line ending in the Serial Monitor to "Both NL & CR".
*/

#include <Arduino.h>
#include <esp_now.h>
#include <esp_idf_version.h>
#include <WiFi.h>
#include <esp_wifi.h>

#define MAX_DEVICE_CONNECTIONS 16 // max amount of devices we allow a conncetion to, note that the max with encrypted devices is 7

typedef struct __attribute__((packed)) {
  uint32_t seq;
  int16_t  data1;    // 2315 = 23.15 C
  uint16_t data2;
} Payload;              // must be identical in both sketches

const uint8_t CHANNEL = 1;

uint8_t this_device_mac[6];
const uint8_t receiverMac[MAX_DEVICE_CONNECTIONS][6] = { // must contain every mac including own
  {0x58, 0xE6, 0xC5, 0xF8, 0x9D, 0x80},
  {0x58, 0xe6, 0xc5, 0xf7, 0x4d, 0x20}
};

volatile bool sendDone = false, sendOk = false;

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
void onSent(const wifi_tx_info_t *info, esp_now_send_status_t status)
#else
void onSent(const uint8_t *mac, esp_now_send_status_t status)
#endif
{
  sendOk = (status == ESP_NOW_SEND_SUCCESS);
  sendDone = true;
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  WiFi.mode(WIFI_STA);
  WiFi.setChannel(CHANNEL);
  while (!WiFi.STA.started()) delay(10);

  if (esp_now_init() != ESP_OK) { Serial.println("esp_now_init failed"); while (true) delay(1000); }
  esp_now_register_send_cb(onSent);

  // save this devices mac address
  WiFi.macAddress(this_device_mac);
  Serial.print(WiFi.macAddress());

  esp_now_peer_info_t peer = {};
  peer.channel = 0;                 // 0 = use the current channel
  peer.ifidx   = WIFI_IF_STA;
  peer.encrypt = false;
  for (int i = 0; i < MAX_DEVICE_CONNECTIONS; i++) {
    if (memcmp(receiverMac[i], this_device_mac, 6)) {break;}
    memcpy(peer.peer_addr, receiverMac[i], 6);
    if (esp_now_add_peer(&peer) != ESP_OK) { Serial.println("add_peer failed"); while (true) delay(1000); }
  }
}

void loop() {
  static uint32_t seq = 0;
  Payload p = { seq++, 2315, 3987 };

  sendDone = false;
  // esp_err_t err = esp_now_send(receiverMac, (const uint8_t *)&p, sizeof(p));
  // if (err == ESP_OK) {
  //   uint32_t t0 = millis();
  //   while (!sendDone && millis() - t0 < 200) delay(1);   // wait for the send callback
  //   Serial.printf("#%lu %s\n", (unsigned long)p.seq, sendOk ? "acked" : "NOT acked");
  // } else {
  //   Serial.printf("esp_now_send: %s\n", esp_err_to_name(err));
  // }
  // delay(1000);
}