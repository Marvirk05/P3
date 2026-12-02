"""Reads FFT spectrum / timing lines from a serial port and saves them to a CSV file."""

import argparse
import csv
import sys

import serial


def parse_line(line):
    """Return [type, value1, value2] for an 'F,...','T,...' or 'P,...' line, else None."""
    parts = line.split(",")
    if len(parts) != 4 or parts[0] not in ("F", "T", "P"):
        return None
    try:
        float(parts[2])  # Frequency unless it is a timing line
        float(parts[3])  # Amplitude unless it is a timing line
    except ValueError:
        return None
    return parts


def save(ser, out_path):
    """Saves the data from the serial port to a CSV file."""
    rows = 0

    with open(out_path, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["Type", "Value1", "Value2"])

        try:
            while True:
                raw = ser.readline()
                if not raw.endswith(b"\n"):
                    continue  # timeout, or only half a line arrived

                line = raw.decode("utf-8", errors="replace").strip()
                parts = parse_line(line)

                if parts is None:
                    f.flush()
                    print(f"board: {line}")
                    if line.startswith("Run finished"):
                        break  # the board says it is done
                    continue

                writer.writerow(parts)
                rows += 1

            print(f"\nDone. {rows} rows saved to {out_path}")

        except KeyboardInterrupt:
            print(f"\nStopped. {rows} rows saved to {out_path}")
        finally:
            ser.close()


def main():
    parser = argparse.ArgumentParser(description="Logs FFT spectrum lines and saves them to a CSV file.")
    parser.add_argument("--port", default="COM5", help="serial port, e.g. COM3")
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

    try:
        ser.set_buffer_size(rx_size=1 << 20)
    except (AttributeError, serial.SerialException):
        pass

    print(f"Logging {args.port} @ {args.baud} baud -> {args.out}")
    print("Press Ctrl+C to stop.\n")
    save(ser, args.out)


if __name__ == "__main__":
    main()