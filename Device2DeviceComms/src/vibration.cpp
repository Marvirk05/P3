#include "vibration.h"
#include <Arduino.h>
#include <Wire.h>
#include <arduinoFFT.h>
#include <esp_task_wdt.h>

namespace {
constexpr uint8_t ADXL345 = 0x53;
constexpr uint8_t DATA_RATE = 0x2C, POWER_CTL = 0x2D, INT_SOURCE = 0x30;
constexpr uint8_t DATA_FORMAT = 0x31, DATA_X0 = 0x32, FIFO_CTL = 0x38, FIFO_STATUS = 0x39;
constexpr uint16_t FFT_SAMPLES = 8192;
constexpr float SAMPLING_FREQ = 400.0f;
float real[FFT_SAMPLES], imag[FFT_SAMPLES];
ArduinoFFT<float> fft(real, imag, FFT_SAMPLES, SAMPLING_FREQ);

bool writeRegister(uint8_t reg, uint8_t value) {
    Wire.beginTransmission(ADXL345);
    Wire.write(reg);
    Wire.write(value);
    return Wire.endTransmission() == 0;
}

bool readBytes(uint8_t reg, uint8_t *data, size_t count) {
    Wire.beginTransmission(ADXL345);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0 || Wire.requestFrom(ADXL345, count) != count) return false;
    for (size_t i = 0; i < count; ++i) data[i] = Wire.read();
    return true;
}

// Reading all six axis bytes advances the FIFO. Only Z goes into the FFT.
void recordBlock() {
    writeRegister(FIFO_CTL, 0x00);
    writeRegister(FIFO_CTL, 0x80);
    uint8_t flags, waiting, axes[6];
    readBytes(DATA_X0, axes, sizeof(axes));
    readBytes(INT_SOURCE, &flags, 1);
    writeRegister(POWER_CTL, 0x08);

    uint16_t count = 0;
    uint32_t started = millis();
    while (count < FFT_SAMPLES) {
        delay(10);
        if (!readBytes(INT_SOURCE, &flags, 1) || !readBytes(FIFO_STATUS, &waiting, 1)) {
            count = 0;
            continue;
        }
        if (flags & 1) count = 0;  // FIFO overrun: a gap invalidates the current block.
        uint16_t beforeRead = count;
        waiting &= 0x3f;
        for (unsigned i = 0; i < waiting && count < FFT_SAMPLES; ++i) {
            if (!readBytes(DATA_X0, axes, sizeof(axes))) {
                count = 0;
                break;
            }
            int16_t z = (int16_t)((axes[5] << 8) | axes[4]);
            real[count] = z * 0.0039f;
            imag[count++] = 0;
            delayMicroseconds(5);
        }
        // A block takes 20.48 s. Allow one full restart, but repeated overruns must time out.
        if (count > beforeRead && millis() - started < 45000) {
            ESP_ERROR_CHECK(esp_task_wdt_reset());
        }
    }
    writeRegister(POWER_CTL, 0x00);
}

// Martin's peak search, including the three-bin frequency interpolation.
uint8_t findPeaks(Peak *peaks, uint8_t limit) {
    if (limit == 0) return 0;
    const int half = FFT_SAMPLES / 2;
    float highest = 0;
    for (int k = 1; k < half; ++k) highest = max(highest, real[k]);
    const float threshold = max(0.002f, 0.10f * highest);

    uint8_t count = 0;
    for (int k = 1; k < half - 1; ++k) {
        float a = real[k - 1], b = real[k], c = real[k + 1];
        if (!(b > a && b >= c && b >= threshold)) continue;
        if (count == limit && b <= peaks[count - 1].amp) continue;
        int pos = count < limit ? count++ : count - 1;
        while (pos > 0 && peaks[pos - 1].amp < b) {
            peaks[pos] = peaks[pos - 1];
            --pos;
        }
        float offset = 0.5f * (a - c) / (a - 2 * b + c);
        peaks[pos] = {(k + offset) * SAMPLING_FREQ / FFT_SAMPLES, b};
    }
    return count;
}
}

void beginVibrationSensor() {
    Wire.begin(19, 20);
    Wire.setClock(400000);
    uint8_t id = 0;
    if (!readBytes(0x00, &id, 1) || id != 0xE5 ||
        !writeRegister(POWER_CTL, 0) || !writeRegister(DATA_FORMAT, 0x0B) ||
        !writeRegister(DATA_RATE, 0x0C)) {
        Serial.println("Check ADXL345 wiring: SDA 19, SCL 20, address 0x53.");
        while (true) delay(1000);
    }
}

uint8_t measurePeaks(Peak *peaks, uint8_t maxPeaks) {
    recordBlock();
    fft.dcRemoval();
    fft.windowing(FFTWindow::Hann, FFTDirection::Forward);
    fft.compute(FFTDirection::Forward);
    fft.complexToMagnitude();
    // arduinoFFT 2.0.4 uses 0.54 * (1 - cos) for Hann. Account for its gain in g.
    const float amplitudeScale = 2.0f / (0.54f * FFT_SAMPLES);
    for (int k = 0; k < FFT_SAMPLES / 2; ++k) real[k] *= amplitudeScale;
    return findPeaks(peaks, maxPeaks);
}
