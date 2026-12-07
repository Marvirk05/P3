# ESP32 sensor and gateway

The sensor cycle, watchdog and role selection are in `src/main.c`. Arduino calls `firmware_setup()` and `firmware_loop()` through `src/arduino_bridge.cpp`, which also connects the C code to the team's C++ radio library. The FFT runs on the ESP32. The receiver and outlier detector use Python on the Pi.

Flash the same firmware on every Beetle ESP32-C6. The station MAC in `src/main.c` selects its role. The first address is the gateway connected to the Pi by USB. The next three addresses are the sensors in routing order, nearest the gateway first. For another wing, append the same gateway address followed by that wing's sensor addresses. Device IDs are indices in the full list.

From this directory, build with `pio run`. To flash one board, use `pio run -t upload --upload-port PORT`. To see its station MAC and readings, use `pio device monitor -p PORT -b 115200`. The sensor uses an ADXL345 at address 0x53 with SDA on GPIO19 and SCL on GPIO20. The gateway runs without an accelerometer.

## One sensor cycle

1. Release the beam when the sensor prints `Recording vibration`. Martin's FFT uses 8,192 Z-axis samples at 400 Hz (20.48 s), at ±16 g. It reports the strongest local peak that passes the amplitude threshold. A weaker mode becomes visible to this detector when it overtakes the strongest one.
2. The sensor holds the peak and forwards its neighbours' packets. At 55 seconds it reads the battery and queues its measurement. The Beetle's GPIO0 divider reads half the battery voltage. The percentage is a rough linear estimate from 3.3 to 4.2 V. Compare it with a meter on a connected cell. [Beetle schematic](https://dfimg.dfrobot.com/60c1e008bddfc41c3293de80/wiki/68dbe234c15e4e218d4c9b54a674ea61.pdf)
3. At about 60 seconds the sensor sleeps for 900 seconds. All 16 sensor queue slots have space in RTC memory for timer sleep. A full queue withholds the ACK for new relay packets so the sender keeps its copy. The sensor retries its own capture until the awake period ends. If the queue is still full, it logs the skipped local capture and sleeps with the older packets. A power cut or reset can lose pending packets. A radio attempt already in progress can extend the awake period.
4. The 10-second task watchdog monitors the main loop. During the long capture it is fed when the FIFO supplies samples. A single overrun can restart the block. Repeated overruns stop feeding the watchdog after 45 seconds of acquisition. A stalled sensor or loop can therefore trigger a reboot.

Sensors try earlier addresses on the same wing in order, up to three attempts per hop, ending with the always-awake gateway. This lets a staggered or rebooted node deliver directly when the gateway is in range. A node beyond that range needs a reachable relay awake at the same time. With fixed 60 s / 900 s cycles, incompatible wake offsets there can delay delivery indefinitely.

## Read the gateway on the Pi

On the ESP32 plugged into the Pi, `main.c` passes each received measurement to `send_measurement_to_pi()` in `src/arduino_bridge.cpp`. Its current implementation writes the bench format for `gateway_receiver.py`. The team's final USB function can be connected there.

Close the serial monitor for the gateway. Run these commands from the repository root.

```sh
python -m pip install pyserial
python gateway_receiver.py --port /dev/ttyACM0 --out captures.csv
```

The local gateway sends one USB line per measurement, for example `M,2,20750,12.345,0.08421,76,58e6c5f74d20,55,0`. The first five values are device ID, sensor clock (ms), frequency (Hz), amplitude (g) and estimated battery (%). The last three come from the original radio packet: source MAC, packet sequence and zero-based measurement index. The Pi adds UTC receipt time. A 0 Hz / 0 g capture has no qualifying peak. Battery code 255 leaves the battery field empty.

The Pi checks the source MAC, packet sequence, measurement index and sensor timestamp before scoring or appending a row. Relays and retries preserve those values. The sequence starts at a random 32-bit value on boot, so sensor clock reset or wrap (about 50 days) alone cannot merge two captures. An exact repeat of all four fields is indistinguishable. The final USB writer needs to preserve these identity fields.

Use one logger per CSV. Restarting it with the same file reloads its capture IDs. A new file starts a new history. For a CSV from the older bench logger, choose a new output filename. Old six-field USB rows have no packet identity and the new logger skips them with a diagnostic.

For live outlier scores, install `requirements-ml.txt` as well. Supply a baseline trained with `--profile pi` and the board positions you verified on the rig. For example, if sensor 2 is at the middle, add `--sensor 2 midt --baseline path/to/outlier.joblib`. Use another `--sensor` for each mounted board. Each sensor gets one decision per capture. A missing peak or a peak outside the detector's band has no score.

Use fresh healthy captures from this firmware or matching raw recordings to fit the baseline. The older sketch scaled its Hann spectrum by 4/N. With arduinoFFT 2.0.4 that produces amplitudes 1.08 times the reference value. This firmware compensates for the library's window gain. If reusing peak CSVs recorded with that exact older combination, divide their amplitudes by 1.08 before training. For new training files, take one gateway row per release and save its two peak values under the existing `frequency,amplitude` header.

For the first bench test, compare one sensor's printed ID, timestamp, Hz, g and battery with its row in the Pi CSV. Then start the root, middle and tip 60 seconds apart and repeat with only the tip rebooted two minutes out of phase. Check direct gateway range with both relays unavailable. With the gateway off, check that the queue retains up to 16 packets through timer sleep and catch-up delivers them when it returns. Replay an old packet after 16 intervening packets and confirm its capture ID appears once in the Pi log.
