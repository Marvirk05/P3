#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "measurement.h"

#ifdef __cplusplus
extern "C" {
#endif

void firmware_setup(void);
void firmware_loop(void);

int station_index(const uint8_t devices[][6], uint8_t count);
// Returns true when this ESP is the gateway.
bool radio_begin(const uint8_t devices[][6], uint8_t count,
                 const uint8_t wing[][6], uint8_t wing_count);
void radio_create_measurement(const Peak (&p)[PEAKS_PER_MEASUREMENT], uint32_t timestamp,
                              uint8_t battery, Measurement *out);
bool radio_add_to_queue(Measurement *measurement);
bool radio_sendall(void);
bool radio_prepare_for_sleep(void);
bool receive_from_sensors(ReceivedMeasurement *out);
void send_measurement_to_pi(const ReceivedMeasurement *received);
void usb_printf(const char *format, ...) __attribute__((format(printf, 1, 2)));

#ifdef __cplusplus
}
#endif
