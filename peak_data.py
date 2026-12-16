"""Read one release of the beam and return its strongest (Hz, g) peaks."""

import csv
import math
from pathlib import Path

import numpy as np

# (FFT block length at 400 Hz, maximum reported peaks). Match acquisition at training and inference.
FFT_PROFILES = {"bench": (1024, 10), "pi": (8192, 2)}
RAW_RANGES = {400: 16, 800: 2, 3200: 16}  # Sample rate to g range for the group's raw recordings
MIN_AMPLITUDE = 0.002  # g
MAX_FREQUENCY = 100    # Hz


def block_peaks(samples, hz, limit):
    # Same Z-axis, Hann window and peak search as the ESP32 FFT sketch.
    size = len(samples)
    signal = (samples - samples.mean()) * np.hanning(size)
    spectrum = 4 * np.abs(np.fft.rfft(signal)[:size // 2]) / size
    threshold = max(MIN_AMPLITUDE, 0.10 * spectrum[1:].max())
    left, middle, right = spectrum[:-2], spectrum[1:-1], spectrum[2:]
    tops = np.flatnonzero((middle > left) & (middle >= right) & (middle >= threshold)) + 1
    peaks = []
    for k in tops:
        a, b, c = spectrum[k - 1:k + 2]
        offset = 0.5 * (a - c) / (a - 2 * b + c)
        peaks.append(((k + offset) * hz / size, b))
    return sorted(peaks, key=lambda peak: peak[1], reverse=True)[:limit]


def raw_peaks(path, profile):
    rows = np.genfromtxt(path, delimiter=",", names=True, ndmin=1, encoding="utf-8-sig", case_sensitive="lower")
    index, time, z = rows["index"], rows["time_s"], rows["z_raw"]
    if len(z) < 2 or not np.isfinite([index, time, z]).all():
        raise ValueError("The raw recording is too short or has missing numbers.")
    if (index < 0).any() or (index != np.floor(index)).any() or (np.diff(index) <= 0).any():
        raise ValueError("The sample numbers repeat or restart. Use one recording per file.")
    if time[-1] <= time[0]:
        raise ValueError("The time column must increase.")
    hz = round((index[-1] - index[0]) / (time[-1] - time[0]))
    if hz not in RAW_RANGES or not np.allclose(time, index / hz, rtol=0, atol=0.000051):
        raise ValueError("The times do not match a supported logger rate. Check --rate and indstillinger.py.")
    limit = RAW_RANGES[hz] * 256  # Full resolution ADXL345 raw counts
    if (z != np.floor(z)).any() or (z < -limit).any() or (z >= limit).any():
        raise ValueError("The raw Z readings exceed the configured sensor range.")

    block_samples, peak_limit = FFT_PROFILES[profile]
    size = round(hz * block_samples / 400)
    peaks = []
    for start in range(0, len(z) - size + 1, size):
        end = start + size
        block = z[start:end]
        if index[end - 1] - index[start] != size - 1:
            continue  # Some samples were lost in this block.
        if (block == -limit).any() or (block == limit - 1).any():
            continue  # The Z signal hit the sensor limit.
        peaks.extend(block_peaks(block * 0.0039, hz, peak_limit))
    return peaks


def serial_peaks(lines):
    peaks = []
    last_block = 0
    finished = False
    for line in lines:
        line = line.rsplit(" -> ", 1)[-1].strip()  # Arduino Monitor can add a timestamp.
        if line.lower() == "kind,frequency,amplitude":
            raise ValueError("Multiple CSV headers. Save one beam release per file.")
        if line.startswith("Run finished"):
            if finished:
                raise ValueError("Multiple runs in one file. Save one beam release per file.")
            finished = True
        if finished and line.startswith(("P,", "F,", "T,")):
            raise ValueError("Multiple runs in one file. Save one beam release per file.")
        if not line.startswith("P,"):
            continue  # F rows are spectrum bins, T rows are diagnostics.
        fields = line.split(",")
        if len(fields) == 4:
            block = int(fields[1])  # Older firmware included a block number.
            if block < 1 or block < last_block:
                raise ValueError("FFT block numbers restarted within this release.")
            last_block = block
        elif len(fields) != 3:
            raise ValueError("Expected P,frequency,amplitude or P,block,frequency,amplitude.")
        peaks.append((float(fields[-2]), float(fields[-1])))
    return peaks


def select_peaks(peaks, profile):
    """Select the same physical features for files and incoming receiver measurements."""
    usable = []
    for peak in peaks:
        if isinstance(peak, dict):
            frequency, amplitude = peak["frequency"], peak["amplitude"]
        else:
            frequency, amplitude = peak
        if (frequency, amplitude) == (0, 0):
            continue  # Empty peak slot.
        if not math.isfinite(frequency) or not math.isfinite(amplitude) or frequency <= 0 or amplitude < 0:
            raise ValueError("A peak has an invalid frequency (Hz) or amplitude (g).")
        if frequency <= MAX_FREQUENCY and amplitude >= MIN_AMPLITUDE:
            reported_hz = round(frequency, 3 if profile == "pi" else 2)
            if reported_hz > 0:
                usable.append((reported_hz, round(amplitude, 5)))
    if not usable:
        raise ValueError("No usable peaks in (0, 100] Hz. Check the recording and sensor range.")
    return sorted(usable, key=lambda peak: (-peak[1], peak[0]))[:FFT_PROFILES[profile][1]]


def read_peaks(path, profile="bench"):
    """Read one position and one release from raw, serial, Pi CSV or database-export data."""
    with Path(path).open(encoding="utf-8-sig", newline="") as handle:
        reader = csv.reader(handle)
        header = [column.strip().lower() for column in next(reader, [])]
        if {"index", "time_s", "z_raw"}.issubset(header):
            peaks = raw_peaks(path, profile)
        elif header == ["kind", "frequency", "amplitude"]:
            peaks = serial_peaks(handle)
        elif sorted(header) == ["amplitude", "frequency"]:
            freq_col = header.index("frequency")
            peaks = []
            for row in reader:
                if not row:
                    continue
                if len(row) != 2:
                    raise ValueError("Expected one frequency and one amplitude per row.")
                peaks.append((float(row[freq_col]), float(row[1 - freq_col])))
        else:
            handle.seek(0)
            peaks = serial_peaks(handle)
    return select_peaks(peaks, profile)
