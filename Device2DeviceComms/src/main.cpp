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
#include "D2DComms.h"

#define MAX_DEVICE_CONNECTIONS 16 // max amount of devices we allow a conncetion to, note that the max with encrypted devices is 7
const uint8_t CHANNEL = 1;

DeviceToDeviceComms D2DComms;

uint8_t this_device_mac[6];

void setup() {
  Serial.begin(115200);
  delay(1000);
  WiFi.mode(WIFI_STA);
  WiFi.setChannel(CHANNEL);
  while (!WiFi.STA.started()) delay(10);


  // save this devices mac address
  WiFi.macAddress(this_device_mac);
  Serial.print(WiFi.macAddress());

  delay(1000);
  D2DComms = DeviceToDeviceComms();
  D2DComms.begin();
}

uint8_t receiver[6] = {0x58, 0xE6, 0xC5, 0xF7, 0x4D, 0x20};
void loop() {
  static uint32_t seq = 0;
  Payload p = { seq++, 2315, 3987 };

  D2DComms.send_to(p, receiver);
  delay(1000);
}