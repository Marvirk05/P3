#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/time.h>
#include "esp32-hal.h"
#include "esp_sleep.h"
#include "esp_task_wdt.h"
#include "arduino_bridge.h"
#include "vibration.h"

#define AWAKE_MS 60000U
#define SEND_AT_MS (AWAKE_MS - 5000U)
#define SLEEP_US (900ULL * 1000000ULL)

// Each wing starts with the gateway, followed by sensors from root to tip.
static const uint8_t devices[][6] = {
    {0x58, 0xE6, 0xC5, 0xF7, 0x4D, 0x20},
    {0x58, 0xE6, 0xC5, 0xF8, 0x92, 0xC8},
    {0x58, 0xE6, 0xC5, 0xF8, 0x9D, 0x80},
    {0x58, 0xE6, 0xC5, 0xF7, 0x7B, 0xCC}
};
enum { DEVICE_COUNT = sizeof(devices) / sizeof(devices[0]) };
static bool is_gateway;

static void start_watchdog(void) {
    esp_task_wdt_config_t config = {
        .timeout_ms = 10000,
#if CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0
        .idle_core_mask = 1,
#endif
        .trigger_panic = true
    };
    esp_err_t status = esp_task_wdt_status(NULL);
    if (status == ESP_ERR_INVALID_STATE) {
        ESP_ERROR_CHECK(esp_task_wdt_init(&config));
    } else {
        ESP_ERROR_CHECK(esp_task_wdt_reconfigure(&config));
    }
    if (status != ESP_OK) ESP_ERROR_CHECK(esp_task_wdt_add(NULL));
}

void firmware_setup(void) {
    start_watchdog();
    int self = station_index(devices, DEVICE_COUNT);
    const int devices_per_wing = 4; // count including server
    int self_wing_nr = self/devices_per_wing; // integer division should round down
    if (self < 0) {
        usb_printf("Add this station MAC to the wing list.\n");
        while (true) delay(1000);
    }

    // The next gateway address marks the start of another wing.
    int first = self_wing_nr*devices_per_wing;
    int end = self_wing_nr*devices_per_wing+devices_per_wing-1;
    is_gateway = radio_begin(devices, DEVICE_COUNT, &devices[first], devices_per_wing);
    delay(5000);
    usb_printf(is_gateway? "True" : "False");
    usb_printf("%i", self);
    usb_printf("%i", self_wing_nr);
    if (!is_gateway) beginVibrationSensor();
}

static uint8_t battery_percent(void) {
    // GPIO0 reads half the single-cell battery voltage on the Beetle.
    int mv = 2 * (int)analogReadMilliVolts(0);
    if (mv < 2500 || mv > 4350) return 255;
    if (mv <= 3300) return 0;
    if (mv >= 4200) return 100;
    return (uint8_t)((mv - 3300) * 100 / 900);
}

static void run_sensor(void) {
    const unsigned long cycle_start = millis();
    bool queued = false;
    Peak peaks[PEAKS_PER_MEASUREMENT];
    usb_printf("Recording vibration\n");
    if (measurePeaks(&peaks, PEAKS_PER_MEASUREMENT) == 0) {
        for(int i = 0; i < PEAKS_PER_MEASUREMENT; i++) {
            peaks[i].amp = 0;
            peaks[i].freq = 0;
        }
        queued = true; // to avoid sending packet if measurePeaks fails
        usb_printf("Warning: Measurement failed");
    }

    struct timeval now;
    gettimeofday(&now, NULL);  // This clock continues across timer wakes.
    uint32_t measured_at = (uint32_t)now.tv_sec * 1000U + now.tv_usec / 1000;

    // Relay neighbours' packets while we hold our own peak until the end of the cycle.
    while (millis() - cycle_start < SEND_AT_MS) {
        radio_sendall();
        ESP_ERROR_CHECK(esp_task_wdt_reset());
        delay(50);
    }

    Measurement measurement;
    radio_create_measurement(peaks, measured_at, battery_percent(), &measurement);
    usb_printf("Sensor %u at %lu ms: battery %u\n",
               measurement.device_nr, (unsigned long)measured_at, measurement.battery_percent);

    
    for (;;) {
        if (!queued) queued = radio_add_to_queue(&measurement);
        radio_sendall();
        if (millis() - cycle_start >= AWAKE_MS) break;
        ESP_ERROR_CHECK(esp_task_wdt_reset());
        delay(50);
    }
    if (!queued) usb_printf("Radio queue full, skipped this capture\n");
    // Keep the radio awake between measurements for the multi-hop test.
    // ESP_ERROR_CHECK(esp_sleep_enable_timer_wakeup(SLEEP_US));
    // esp_deep_sleep_start();
}

void firmware_loop(void) {
    ESP_ERROR_CHECK(esp_task_wdt_reset());
    if (!is_gateway) {
        run_sensor();
        return;
    }

    ReceivedMeasurement received;
    if (receive_from_sensors(&received)) {
        send_measurement_to_pi(&received);
    }
    delay(10);
}
