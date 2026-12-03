"""Reads FFT spectrum from a serial port and saves them to a CSV file."""

import argparse
import csv
import sys
import serial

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
    parser = argparse.ArgumentParser(description="Logs FFT spectrum lines and saves them to a CSV file.")
    parser.add_argument("--port", default="COM10    ", help="serial port, e.g. COM3")
    parser.add_argument("--baud", type=int, default=921600, help="baud rate")
    parser.add_argument("--out", default="adxl345_recording.csv", help="output CSV file")
    args = parser.parse_args()

    try:
        ser = serial.serial_for_url(args.port, args.baud, timeout=1)
    except serial.SerialException as e:
        sys.exit(
            f"Could not open {args.port}: {e}\n"
            "Check the port name and that the Serial Monitor is closed."
        )

    print(f"Logging {args.port} @ {args.baud} baud -> {args.out}")
    print("Press Ctrl+C to stop.\n")
    save(ser, args.out)


if __name__ == "__main__":
    main()