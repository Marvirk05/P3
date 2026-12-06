"""Reads FFT spectrum from a serial port and saves them to a CSV file."""

# Make sure port is set to the e.g. '/dev/ttyUSB' when run on linux

import argparse
import csv
import sys
import serial

from pathlib import Path

OUTPUT_FOLDER = Path(__file__).resolve().parent / "Measurements"

def next_filename(prefix="adxl345", folder=OUTPUT_FOLDER):
    """Returns next unused filename e.g. adxl345_5.csv.
    """
    numbers = []
    for path in folder.glob(f'{prefix}_*.csv'):
        number = path.stem[len(prefix) + 1:]
        if number.isdigit():
            numbers.append(int(number))
    return folder / f'{prefix}_{max(numbers, default=0) + 1}.csv'

def parse_line(line):
    """Returns (kind, value1, value2) for an 'F,...' or 'P,...' line"""
    parts = line.split(",")
    if len(parts) != 3 or parts[0] not in ("F", "P"):
        return None
    try:
        float(parts[1])  # only checks that these are numbers,
        float(parts[2])  # the original text is what gets saved
    except ValueError:
        return None
    return parts[0], parts[1], parts[2]  # Kind, Frequency, Amplitude


def save(ser, measurements):
    """Saves the data from the serial port to a CSV file."""
    rows = 0
    buf = bytearray()
    last_report = 0

    ser.reset_input_buffer()          # drop stale bytes from before we connected

    with open(measurements, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["Kind", "Frequency", "Amplitude"])

        try:
            done = False
            while not done:
                chunk = ser.read(ser.in_waiting or 1)   # blocks up to timeout, then returns b""
                if not chunk:
                    continue
                buf += chunk

                # Only handle complete lines; the incomplete tail stays in buf
                while b"\n" in buf:
                    raw, _, rest = buf.partition(b"\n")
                    buf = bytearray(rest)
                    line = raw.decode("utf-8", errors="replace").strip()
                    parsed = parse_line(line)

                    if parsed is None:
                        if line:
                            print(f"board: {line}")
                        if line.startswith("Run finished"):
                            done = True
                            break
                        continue

                    writer.writerow(parsed)
                    rows += 1

                if rows - last_report >= 500:           # progress instead of printing every row
                    print(f"{rows} rows...")
                    last_report = rows

            print(f"\n{rows} rows have been saved to {measurements}")

        except KeyboardInterrupt:
            print(f"\n{rows} rows have been saved to {measurements}")
        finally:
            ser.close()


def main():
    OUTPUT_FOLDER.mkdir(parents=True, exist_ok=True)

    parser = argparse.ArgumentParser(description="Logs FFT spectrum lines and saves them to a CSV file.")
    parser.add_argument("--port", default="COM7", help="serial port, e.g. COM3") # Change port on Linux
    parser.add_argument("--baud", type=int, default=921600, help="baud rate")
    parser.add_argument("--out", default=None, help="output CSV file")
    args = parser.parse_args()
    out = Path(args.out) if args.out else next_filename()

    try:
        ser = serial.serial_for_url(args.port, args.baud, timeout=1)
    except serial.SerialException as e:
        sys.exit(
            f"Could not open {args.port}: {e}\n"
            "Check the port name and that the Serial Monitor is closed."
        )
    if hasattr(ser, "set_buffer_size"):
        ser.set_buffer_size(rx_size=1 << 20)

    print(f"Logging {args.port} @ {args.baud} baud -> {out}")
    print("Press Ctrl+C to stop.\n")
    save(ser, out)


if __name__ == "__main__":
    main()