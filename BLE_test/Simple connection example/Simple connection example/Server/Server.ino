/*
    Based on Neil Kolban example for IDF: https://github.com/nkolban/esp32-snippets/blob/master/cpp_utils/tests/BLE%20Tests/SampleServer.cpp
    Ported to Arduino ESP32 by Evandro Copercini
    updates by chegewara
*/

#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEServer.h>
#include <stdlib.h>

// See the following for generating UUIDs:
// https://www.uuidgenerator.net/

#define SERVICE_UUID        "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define CHARACTERISTIC_UUID "beb5483e-36e1-4688-b7f5-ea07361b26a8"

BLECharacteristic *pCharacteristic = nullptr;

// stuff for calculating packet loss
int packets_received = 0;
float current_packet_loss = 0;
class MyCharacteristicCallbacks : public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic *pCharacteristic) override { // runs when the characteristic is written to
        int value = atoi(pCharacteristic->getValue().c_str()); // convert String to c_str which is an array and then use atoi to convert array to integer

        // Put your code here!
        // This runs every time a client writes to the characteristic.
        packets_received += 1;
        current_packet_loss = 1 - packets_received/value;
        Serial.println("Packets received: " + String(packets_received));
        Serial.println("Packets expected: " + String(value));
        Serial.println("Packet loss: " + String(current_packet_loss));
        Serial.println();

    }

};

// for resetting packets received when client disconnects
class MyServerCallback : public BLEServerCallbacks {
  void onConnect(BLEClient *pclient) {
    packets_received = 0;
    Serial.println("Client Connected");
  }

  void onDisconnect(BLEClient *pclient) {
    packets_received = 0;
    Serial.println("Client Disconnected");
  }
};

void setup() {
  Serial.begin(115200);
  Serial.println("Starting BLE work!");

  if (!BLEDevice::init("BLE Server Example")) {
    Serial.println("BLE initialization failed!");
    return;
  }

  BLEServer *pServer = BLEDevice::createServer();
  BLEService *pService = pServer->createService(SERVICE_UUID);
  pServer->advertiseOnDisconnect(true);
  pServer->setCallbacks(new BLEServerCallbacks()); // added to reset packets_received
  pCharacteristic =
    pService->createCharacteristic(CHARACTERISTIC_UUID, BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_WRITE);

  pCharacteristic->setCallbacks(new MyCharacteristicCallbacks()); // calls this upon changing the characteristics value
  pCharacteristic->setValue("0");
  pService->start();
  // BLEAdvertising *pAdvertising = pServer->getAdvertising();  // this still is working for backward compatibility
  BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(SERVICE_UUID);
  pAdvertising->setScanResponse(true);
  pAdvertising->setMinPreferred(0x06);  // functions that help with iPhone connections issue
  pAdvertising->setMaxPreferred(0x12);
  BLEDevice::startAdvertising();
  Serial.println("Characteristic defined! Now you can read it in your phone!");
}

void loop() {
  // put your main code here, to run repeatedly:
  delay(2000);
}
