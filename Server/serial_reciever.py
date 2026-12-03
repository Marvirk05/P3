"""Reads FFT spectrum from a serial port and saves them to a CSV file."""

import argparse
import csv
import sys
import serial

from pathlib import Path

OUTPUT_FOLDER = Path(__file__).resolve().parent.parent / "Sensor" / "Measurements" / "CSV"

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
    if len(parts) != 4 or parts[0] not in ("F", "P"):
        return None
    try:
        float(parts[2])  # only checks that these are numbers,
        float(parts[3])  # the original text is what gets saved
    except ValueError:
        return None
    return parts[0], parts[2], parts[3]  # Kind, Frequency, Amplitude


def save(ser, measurements):
    """Saves the data from the serial port to a CSV file."""
    rows = 0

    with open(measurements, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["Kind", "Frequency", "Amplitude"]) # Header row

        try:
            while True:
                raw = ser.readline()
                if not raw.endswith(b"\n"):  # Necessary to avoid lines that are only half read.
                    continue

                line = raw.decode("utf-8", errors="replace").strip()
                parsed = parse_line(line)

                if parsed is None:
                    f.flush()
                    print(f"board: {line}")
                    if line.startswith("Run finished"):
                        break  # The board says it is done
                    continue

                kind, frequency, amplitude = parsed
                print(f"{kind}: {frequency}, {amplitude}")  # shows F, T or P depending on what arrived
                writer.writerow([kind, frequency, amplitude])
                rows += 1

            print(f"\n{rows} rows have been saved to {measurements}")

        except KeyboardInterrupt:
            print(f"\n{rows} rows have been saved to {measurements}")
        finally:
            ser.close()


def main():
    OUTPUT_FOLDER.mkdir(parents=True, exist_ok=True)

    parser = argparse.ArgumentParser(description="Logs FFT spectrum lines and saves them to a CSV file.")
    parser.add_argument("--port", default="COM10    ", help="serial port, e.g. COM3")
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

    print(f"Logging {args.port} @ {args.baud} baud -> {out}")
    print("Press Ctrl+C to stop.\n")
    save(ser, out)


if __name__ == "__main__":
    main()