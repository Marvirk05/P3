#include <Arduino.h>
#include <esp_now.h>
#include <esp_idf_version.h>
#include <WiFi.h>
#include <esp_wifi.h>

typedef struct __attribute__((packed)) {
  uint32_t seq;
  int16_t  tempX100;    // 2315 = 23.15 C
  uint16_t battery_mv;
} Payload;              // must be identical in both sketches

const uint8_t CHANNEL = 1;
uint8_t receiverMac[6] = {0x58, 0xE6, 0xC5, 0xF8, 0x9D, 0x80};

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

  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, receiverMac, 6);
  peer.channel = 0;                 // 0 = use the current channel
  peer.ifidx   = WIFI_IF_STA;
  peer.encrypt = false;
  if (esp_now_add_peer(&peer) != ESP_OK) { Serial.println("add_peer failed"); while (true) delay(1000); }
}

void loop() {
  static uint32_t seq = 0;
  Payload p = { seq++, 2315, 3987 };

  sendDone = false;
  esp_err_t err = esp_now_send(receiverMac, (const uint8_t *)&p, sizeof(p));
  if (err == ESP_OK) {
    uint32_t t0 = millis();
    while (!sendDone && millis() - t0 < 200) delay(1);   // wait for the send callback
    Serial.printf("#%lu %s\n", (unsigned long)p.seq, sendOk ? "acked" : "NOT acked");
  } else {
    Serial.printf("esp_now_send: %s\n", esp_err_to_name(err));
  }
  delay(1000);
}