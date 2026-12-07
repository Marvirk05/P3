/*
    ESP-NOW Serial - Packet loss measurement (unicast)

    Flash the SAME sketch on both boards, only changing peer_mac.
    Each board:
      - sends "PKT,<seq>\n" every SEND_INTERVAL ms (seq = 0, 1, 2, ...)
      - parses incoming lines and tracks which sequence numbers arrived
      - prints stats every STATS_INTERVAL ms

    Packet loss = packets that SHOULD have arrived - packets that DID arrive
    (the receiver works out "should have arrived" from the sequence numbers).
*/

#include <Arduino.h>
#include "ESP32_NOW_Serial.h"
#include "MacAddress.h"
#include "WiFi.h"
#include "esp_wifi.h"

#define ESPNOW_WIFI_MODE_STATION 1
#define ESPNOW_WIFI_CHANNEL 1

#if ESPNOW_WIFI_MODE_STATION
#define ESPNOW_WIFI_MODE WIFI_STA
#define ESPNOW_WIFI_IF   WIFI_IF_STA
#else
#define ESPNOW_WIFI_MODE WIFI_AP
#define ESPNOW_WIFI_IF   WIFI_IF_AP
#endif

// MAC address of the OTHER board
// Daniels ESP32 NodeMCU: C8:85:41:C5:F0:AC  
// Martins ESP32-C6 -> 58:E6:C5:F7:4D:20
// Martin 2 58:E6:C5:F7:7B:CC
// Lasse 58:E6:C5:F8:9D:80
// Sidste esp 58:E6:C5:F8:9D:C8

const MacAddress peer_mac({0x58, 0xE6, 0xC5, 0xF8, 0x92, 0xC8});

ESP_NOW_Serial_Class NowSerial(peer_mac, ESPNOW_WIFI_CHANNEL, ESPNOW_WIFI_IF);

const unsigned long SEND_INTERVAL  = 10;   // ms between packets (lower = more stress)
const unsigned long STATS_INTERVAL = 10000;  // ms between stats printouts

// ---- TX stats ----
uint32_t txSeq = 0;        // next sequence number to send
uint32_t txSent = 0;       // packets successfully handed to ESP-NOW
uint32_t txSkipped = 0;    // times the send buffer was full (not network loss)
unsigned long lastSend = 0;

// ---- RX stats ----
uint32_t rxReceived = 0;   // packets actually received
uint32_t rxFirstSeq = 0;   // first seq seen in this session
uint32_t rxLastSeq = 0;    // highest seq seen
bool rxStarted = false;
unsigned long lastStats = 0;

String rxLine;

void resetRxStats() {
  rxReceived = 0;
  rxStarted = false;
}

void handleLine(const String &line) {
  if (!line.startsWith("PKT,")) return;

  uint32_t seq = strtoul(line.c_str() + 4, nullptr, 10);

  // Sequence went backwards or repeated -> the sender rebooted, start over
  if (rxStarted && seq <= rxLastSeq) {
    Serial.println("Sender restarted - resetting RX stats");
    resetRxStats();
  }

  if (!rxStarted) {
    rxStarted = true;
    rxFirstSeq = seq;
  }
  rxLastSeq = seq;
  rxReceived++;
}

void printStats() {
  Serial.println("---------- STATS ----------");
  Serial.printf("TX: sent=%u  skipped(buffer full)=%u\n", txSent, txSkipped);

  if (rxStarted) {
    uint32_t expected = rxLastSeq - rxFirstSeq + 1;
    uint32_t lost = expected - rxReceived;
    float lossPct = expected ? (100.0f * lost / expected) : 0.0f;
    Serial.printf("RX: received=%u  expected=%u  lost=%u  loss=%.2f%%\n",
                  rxReceived, expected, lost, lossPct);
  } else {
    Serial.println("RX: nothing received yet");
  }
  Serial.println("---------------------------");
}

void setup() {
  Serial.begin(115200);

  WiFi.mode(ESPNOW_WIFI_MODE);
  WiFi.setChannel(ESPNOW_WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);

  while (!(WiFi.STA.started() || WiFi.AP.started())) {
    delay(100);
  }

  Serial.print("MAC Address: ");
  Serial.println(ESPNOW_WIFI_MODE == WIFI_AP ? WiFi.softAPmacAddress() : WiFi.macAddress());

  NowSerial.begin(115200);
  Serial.println("Packet loss test started\n");
}

void loop() {
  // 1. Receive: build lines from the incoming byte stream
  while (NowSerial.available()) {
    char c = (char)NowSerial.read();
    if (c == '\n') {
      handleLine(rxLine);
      rxLine = "";
    } else if (c != '\r') {
      rxLine += c;
      if (rxLine.length() > 40) rxLine = "";  // garbage protection
    }
  }

  // 2. Send a numbered packet every SEND_INTERVAL ms
  if (millis() - lastSend >= SEND_INTERVAL) {
    lastSend = millis();

    if (NowSerial.availableForWrite()) {
      NowSerial.printf("PKT,%u\n", txSeq);
      txSeq++;
      txSent++;
    } else {
      txSkipped++;
    }
  }

  // 3. Print stats
  if (millis() - lastStats >= STATS_INTERVAL) {
    lastStats = millis();
    printStats();
  }
;
}
