#include <Arduino.h>
#include <WiFi.h>
#include <stdarg.h>
#include "D2SComms.h"
#include "arduino_bridge.h"

static DeviceToServerComms comms;

void setup() {
    Serial.begin(115200);
    firmware_setup();
}

void loop() {
    firmware_loop();
}

int station_index(const uint8_t devices[][6], uint8_t count) {
    WiFi.mode(WIFI_STA);
    while (!WiFi.STA.started()) delay(10);
    WiFi.setChannel(1);

    uint8_t mac[6];
    WiFi.macAddress(mac);
    Serial.println(WiFi.macAddress());
    return mac_index_in_list(devices, count, mac);
}

bool radio_begin(const uint8_t devices[][6], uint8_t count,
                 const uint8_t wing[][6], uint8_t wing_count) {
    comms.begin(devices, count, wing, wing_count);
    if (comms.is_server) Serial.setTxTimeoutMs(10);
    return comms.is_server;
}

void radio_create_measurement(const Peak (&p)[PEAKS_PER_MEASUREMENT], uint32_t timestamp,
                              uint8_t battery, Measurement *out) {
    create_measurement(p, timestamp, battery, out);
}

bool radio_add_to_queue(Measurement *measurement) {
    return comms.add_to_queue(*measurement);
}

bool radio_sendall(void) {
    return comms.sendall();
}

bool radio_prepare_for_sleep(void) {
    if (!comms.prepare_for_sleep()) return false;
    WiFi.mode(WIFI_OFF);
    return true;
}

bool receive_from_sensors(ReceivedMeasurement *out) {
    // Leave the measurement queued until USB has room for its full line.
    return Serial && Serial.availableForWrite() >= 80 && comms.recv(*out);
}

void send_measurement_to_pi(const ReceivedMeasurement *received) {
    // Bench format for gateway_receiver.py until the team's USB function is ready.
    const Measurement &m = received->measurement;
    const uint8_t *mac = received->source_mac;
    Serial.printf("M,%u,%lu,%.3f,%.5f,%.3f,%.5f,%u,%02x%02x%02x%02x%02x%02x,%lu,%u\n", m.device_nr, (unsigned long)m.time,
                  m.peaks[0].freq, m.peaks[0].amp,m.peaks[1].freq, m.peaks[1].amp, m.battery_percent,
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5],
                  (unsigned long)received->packet_seq, received->packet_index);
}

void usb_printf(const char *format, ...) {
    va_list args;
    va_start(args, format);
    Serial.vprintf(format, args);
    va_end(args);
}
