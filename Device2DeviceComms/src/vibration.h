#pragma once
#include <stdint.h>

typedef struct Peak {
    float freq;  // Hz
    float amp;   // g
} Peak;

#ifdef __cplusplus
extern "C" {
#endif

void beginVibrationSensor(void);
uint8_t measurePeaks(Peak *peaks, uint8_t maxPeaks);

#ifdef __cplusplus
}
#endif
