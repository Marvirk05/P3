// Device to Device communication
#include <arduino.h>
#include "D2DComms.h"


bool DeviceToDeviceComms::send_to(const String& message, ESP_NOW_Serial_Class receiver) {
    Serial.printf("sending: %s", message);
    for(int i = 0; i < message.length(); i++) {
        while(receiver.availableForWrite()) {
            receiver.write(message[i]);
        }
    }
    return true;
}

bool DeviceToDeviceComms::receive_from(const int timeout, int& output_array) {
    
}