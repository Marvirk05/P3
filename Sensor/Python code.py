"""
Logs every ADXL345 sample sent by adxl345_fifo.ino to a CSV file.

The sketch sends one line per sample:
    D,<index>,<x_raw>,<y_raw>,<z_raw>
and once per second a status line, for example:
    Samples/s: 800  | X: 0.01 g  Y: 0.02 g  Z: 1.00 g  | Overruns: 0

Usage:
    uv run --with pyserial adxl345_fifo_logger.py --port COM3
    (or, inside a venv with pyserial installed:  python adxl345_fifo_logger.py --port COM3)

Stop with Ctrl+C. Close the Arduino Serial Monitor first, because only one
program can use the COM port at a time.

How loss is detected:
  - "lost" (printed here) counts samples missing between the ESP32 and the PC,
    found by checking that the index goes up by exactly 1 every time.
  - "Overruns" (from the board's status line) counts times the sensor's own FIFO
    filled up before the ESP32 emptied it.
Both should stay at 0.
"""

import argparse
import csv
import sys
from datetime import datetime

import serial

SCALE_G_PER_LSB = 0.0039  # same value as in the sketch (full resolution mode)


def parse_sample(line):
    """Return (index, x, y, z) from a 'D,...' line, or None if it isn't one."""
    parts = line.split(",")
    if len(parts) != 5 or parts[0] != "D":
        return None
    try:
        return int(parts[1]), int(parts[2]), int(parts[3]), int(parts[4])
    except ValueError:
        return None


def run(ser, out_path, rate):
    expected = None  # the index we expect to see next
    rows = 0
    lost = 0

    with open(out_path, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(
            ["index", "time_s", "x_raw", "y_raw", "z_raw", "x_g", "y_g", "z_g"]
        )

        try:
            while True:
                raw = ser.readline()
                if not raw.endswith(b"\n"):
                    continue  # timeout, or only half a line arrived

                line = raw.decode("utf-8", errors="replace").strip()
                sample = parse_sample(line)

                if sample is None:
                    # Status line, ready message or other text from the board.
                    # These arrive about once per second, so flush the file here.
                    f.flush()
                    print(f"{rows} rows saved | {lost} lost | board: {line}")
                    continue

                idx, x, y, z = sample

                if expected is not None and idx != expected:
                    if idx > expected:
                        missing = idx - expected
                        lost += missing
                        print(f"WARNING: {missing} samples missing before index {idx}")
                    else:
                        # Index restarted at 0, the board was reset. The time column
                        # restarts from 0 as well.
                        print(f"Index went backwards ({expected} -> {idx}), board reset?")
                expected = idx + 1

                writer.writerow(
                    [
                        idx,
                        f"{idx / rate:.4f}",  # time from the sample number, not the PC clock
                        x,
                        y,
                        z,
                        f"{x * SCALE_G_PER_LSB:.4f}",
                        f"{y * SCALE_G_PER_LSB:.4f}",
                        f"{z * SCALE_G_PER_LSB:.4f}",
                    ]
                )
                rows += 1

        except KeyboardInterrupt:
            print(f"\nStopped. {rows} rows saved to {out_path}, {lost} samples lost.")
        finally:
            ser.close()


def main():
    parser = argparse.ArgumentParser(description="Log every ADXL345 sample to CSV")
    parser.add_argument("--port", default="COM5", help="serial port, e.g. COM3")
    parser.add_argument("--baud", type=int, default=921600, help="baud rate (must match the sketch)")
    parser.add_argument("--rate", type=float, default=400.0, help="sensor data rate in Hz, used for the time column")
    default_name = datetime.now().strftime("adxl345_fifo_%Y%m%d_%H%M%S.csv")
    parser.add_argument("--out", default=default_name, help="output CSV file")
    args = parser.parse_args()

    try:
        ser = serial.serial_for_url(args.port, args.baud, timeout=1)
    except serial.SerialException as e:
        sys.exit(
            f"Could not open {args.port}: {e}\n"
            "Check the port name and that the Serial Monitor is closed."
        )

    # A bigger receive buffer gives the PC more room if it is busy for a moment (Windows only)
    try:
        ser.set_buffer_size(rx_size=1 << 20)
    except (AttributeError, serial.SerialException):
        pass

    print(f"Logging {args.port} @ {args.baud} baud -> {args.out}")
    print("Press Ctrl+C to stop.\n")
    run(ser, args.out, args.rate)


if __name__ == "__main__":
    main()