#include <WiFi.h>
#include <esp_now.h>

typedef struct __attribute__((packed)) {
  uint32_t seq;
  int16_t  tempX100;
  uint16_t battery_mv;
} Payload;

const uint8_t CHANNEL = 1;

struct RxItem { uint8_t mac[6]; int8_t rssi; Payload data; };
QueueHandle_t rxQueue;

// Runs in the Wi-Fi task: copy the data and return.
void onReceive(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len != (int)sizeof(Payload)) return;
  RxItem item;
  memcpy(item.mac, info->src_addr, 6);
  item.rssi = info->rx_ctrl->rssi;
  memcpy(&item.data, data, sizeof(Payload));
  xQueueSend(rxQueue, &item, 0);
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  rxQueue = xQueueCreate(16, sizeof(RxItem));

  WiFi.mode(WIFI_STA);
  WiFi.setChannel(CHANNEL);
  while (!WiFi.STA.started()) delay(10);
  Serial.println("Receiver MAC: " + WiFi.macAddress());

  if (esp_now_init() != ESP_OK) { Serial.println("esp_now_init failed"); while (true) delay(1000); }
  esp_now_register_recv_cb(onReceive);
}

void loop() {
  RxItem it;
  if (xQueueReceive(rxQueue, &it, pdMS_TO_TICKS(100)) == pdTRUE) {
    Serial.printf("%02X:%02X:%02X:%02X:%02X:%02X seq=%lu temp=%.2f C batt=%u mV rssi=%d dBm\n",
                  it.mac[0], it.mac[1], it.mac[2], it.mac[3], it.mac[4], it.mac[5],
                  (unsigned long)it.data.seq, it.data.tempX100 / 100.0f, it.data.battery_mv, it.rssi);
  }
}