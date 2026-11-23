"""
Logs the ADXL345 serial output from the ESP32 to a CSV file.

Expects lines in the format printed by the Arduino sketch:
    Samples/s: 800  | X: 0.01 g  Y: 0.02 g  Z: 1.00 g

Usage:
    pip install pyserial
    python adxl345_logger.py --port COM3
    python adxl345_logger.py --port COM3 --baud 115200 --out my_log.csv

Stop with Ctrl+C. Close the Arduino Serial Monitor first, because only one
program can use the COM port at a time.
"""

import argparse
import csv
import re
import sys
import time
from datetime import datetime

import serial

LINE_RE = re.compile(
    r"Samples/s:\s*(\d+)\s*\|\s*"
    r"X:\s*(-?\d+(?:\.\d+)?)\s*g\s+"
    r"Y:\s*(-?\d+(?:\.\d+)?)\s*g\s+"
    r"Z:\s*(-?\d+(?:\.\d+)?)\s*g"
)


def main():
    parser = argparse.ArgumentParser(description="Log ADXL345 serial data to CSV")
    parser.add_argument("--port", default="COM3", help="serial port, e.g. COM3")
    parser.add_argument("--baud", type=int, default=115200, help="baud rate")
    default_name = datetime.now().strftime("adxl345_%Y%m%d_%H%M%S.csv")
    parser.add_argument("--out", default=default_name, help="output CSV file")
    args = parser.parse_args()

    try:
        ser = serial.Serial(args.port, args.baud, timeout=1)
    except serial.SerialException as e:
        sys.exit(
            f"Could not open {args.port}: {e}\n"
            "Check the port name and that the Serial Monitor is closed."
        )

    print(f"Logging {args.port} @ {args.baud} baud -> {args.out}")
    print("Press Ctrl+C to stop.\n")

    rows = 0
    start = time.time()

    with open(args.out, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["pc_time", "elapsed_s", "samples_per_s", "x_g", "y_g", "z_g"])

        try:
            while True:
                raw = ser.readline()
                if not raw:
                    continue  # timeout, no data yet

                line = raw.decode("utf-8", errors="replace").strip()
                match = LINE_RE.search(line)
                if not match:
                    print(f"(ignored) {line}")
                    continue

                rate, x, y, z = match.groups()
                now = time.time()
                writer.writerow(
                    [
                        datetime.now().isoformat(timespec="milliseconds"),
                        f"{now - start:.3f}",
                        int(rate),
                        float(x),
                        float(y),
                        float(z),
                    ]
                )
                f.flush()  # data is safe on disk even if the script is killed
                rows += 1
                print(f"{rows:5d}  rate={rate:>4}  X={x:>6}  Y={y:>6}  Z={z:>6}")

        except KeyboardInterrupt:
            print(f"\nStopped. {rows} rows saved to {args.out}")
        finally:
            ser.close()


if __name__ == "__main__":
    main()