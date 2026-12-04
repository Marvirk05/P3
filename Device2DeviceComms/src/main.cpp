#include <Arduino.h>
#include <esp_now.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include "D2DComms.h"
#include "D2SComms.h"

/// example

#define MAX_DEVICE_CONNECTIONS 16 // max amount of devices we allow a conncetion to, note that the max with encrypted devices is 7
const uint8_t CHANNEL = 1;

DeviceToServerComms D2SComms;

uint8_t this_device_mac[6];

// Must be in ascending order of priority and wings must be segregated so [a1, a2, a3, b1, b2, b3, c1, c2, c3] where a, b, c are wings and 1,2,3 are priorities. Must be DEVICES_PER_WING devices in each wing
const uint8_t receivers[][6] = { // <------------------------------------------------------ should contain all mac addresses, even the ones we dont send to
  {0x58, 0xE6, 0xC5, 0xF8, 0x9D, 0x80},
  {0x58, 0xE6, 0xC5, 0xF7, 0x4D, 0x20},
  {0x58, 0xE6, 0xC5, 0xF8, 0x92, 0xC8}
};
constexpr size_t NUM_RECEIVERS = sizeof(receivers) / sizeof(receivers[0]); // computes the amount of mac addresses defined at compilation time (if i understand it correctly)
const int DEVICES_PER_WING = 2; // <----------- make sure this fits what is true in reality or the test, im assuming all wings have the same amount of sensors
int THIS_DEVICE_WING_NR;
const uint8_t (*this_wing_receivers)[6]; // must point to first receiver on same wing

void setup() {
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);
  delay(2000);
  WiFi.mode(WIFI_STA);
  WiFi.setChannel(CHANNEL);
  while (!WiFi.STA.started()) delay(10);

  // save this devices mac address
  WiFi.macAddress(this_device_mac);
  Serial.println("This devices mac: " + WiFi.macAddress());

  for(int i = 0; i < NUM_RECEIVERS; i++) {
    if (memcmp(receivers[i], this_device_mac, 6) == 0) { // <----------------------------------- find which wing this device is in
      THIS_DEVICE_WING_NR = i / DEVICES_PER_WING; // never negative so should always round down. since automatically rounds towards 0
      this_wing_receivers = &receivers[THIS_DEVICE_WING_NR*DEVICES_PER_WING];
    }
  }

  delay(1000);
  D2SComms.begin(&receivers[0], NUM_RECEIVERS, &receivers[0], NUM_RECEIVERS);
}

#define RECEIVE_ARRAY_SIZE 10
Measurement receive_array[RECEIVE_ARRAY_SIZE] = {0};
int measurements_received;
Measurement p[3] = {};
void loop() {

  if (D2SComms.is_server) {
    measurements_received = D2SComms.recv(receive_array, RECEIVE_ARRAY_SIZE);
    for(int i = 0; i < measurements_received; i++) {
      print_measurement(receive_array[i]);
    }
  } else {
    // create packets
    create_measurement((float)esp_random(), (float)esp_random(), millis(), 100, &p[0]);
    create_measurement((float)esp_random(), (float)esp_random(), millis(), 90, &p[1]);
    create_measurement((float)esp_random(), (float)esp_random(), millis(), 80, &p[2]);
    for(size_t i = 0; i < sizeof(p)/sizeof(p[0]); i++) {
      D2SComms.add_to_queue(p[i]); // add all packets to queue
    }
    D2SComms.sendall(); // send everything in queue
    delay(1000);
  }
}