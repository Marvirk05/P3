#include <Arduino.h>
#include <esp_now.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include "D2DComms.h"
#include "D2SComms.h"

#define MAX_DEVICE_CONNECTIONS 16 // max amount of devices we allow a conncetion to, note that the max with encrypted devices is 7
const uint8_t CHANNEL = 1;

DeviceToDeviceComms D2DComms;

uint8_t this_device_mac[6];

void setup() {
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);
  delay(5000);
  WiFi.mode(WIFI_STA);
  WiFi.setChannel(CHANNEL);
  while (!WiFi.STA.started()) delay(10);


  // save this devices mac address
  WiFi.macAddress(this_device_mac);
  Serial.println("This devices mac: " + WiFi.macAddress());

  delay(1000);
  D2DComms = DeviceToDeviceComms();
  D2DComms.begin();
}

const uint8_t receivers[][6] = { // <------------------------------------------------------ should contain all mac addresses we want to send something to but not a hard requirement
  {0x58, 0xE6, 0xC5, 0xF8, 0x9D, 0x80},
  {0x58, 0xE6, 0xC5, 0xF7, 0x4D, 0x20}
};
constexpr size_t NUM_RECEIVERS = sizeof(receivers) / sizeof(receivers[0]); // computes the amount of mac addresses defined at compilation time (if i understand it correctly)

RxItem received_payload;
void loop() {
  Measurement p[3] = {
    {micros(), {5,3,6}, 20},
    {micros(), {5,4,6}, 19},
    {micros(), {3,4,6}, 18}
  };
  

  for(int i = 0; i < NUM_RECEIVERS; i++) {
    if (memcmp(receivers[i],this_device_mac,6) == 0) {
      while(D2DComms.has_message()){
        D2DComms.recv(100, &received_payload);
      }
    } else {
      delay(50);
      D2DComms.send_to(p, sizeof(p)/sizeof(p[0]), receivers[i]);
    }
  }
  delay(1000);
}