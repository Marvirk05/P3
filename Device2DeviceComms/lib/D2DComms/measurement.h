#pragma once
#include <stdint.h>

#define PEAKS_PER_MEASUREMENT 2

typedef struct Peak {
    float freq;  // Hz
    float amp;   // g
} Peak;

typedef struct __attribute__((packed)) {
    uint32_t time; // Timestamp in the sender's units. main.c uses milliseconds.
    Peak peaks[PEAKS_PER_MEASUREMENT];
    uint8_t battery_percent;
    uint8_t device_nr;
} Measurement;

// The gateway adds the original radio packet identity when unpacking a measurement.
typedef struct {
    Measurement measurement;
    uint32_t packet_seq;
    uint8_t packet_index;
    uint8_t source_mac[6];
} ReceivedMeasurement;
