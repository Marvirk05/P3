import serial
from threading import Thread

from Database.database_specification import app, db

PORT = '/dev/ttyUSB0'

ser = serial.Serial(
    port=PORT, # COMX på Windows
    baudrate=115200,
    timeout=1
)

def receive_readings(connection: serial.Serial):
    line = connection.readline().decode('utf-8').strip()

    if not line:
        return

    values = line.split(',')
    measurement = parse_measurement(values)

    if measurement is None:
        print('Invalid data')
        return

    print(measurement)

def parse_measurement(values):
    if len(values) != 9 or values[0] != 'M':
        return None

    try:
        return {
        'device_nr': int(values[1]),
        'time': int(values[2]),
        'frequency': float(values[3]),
        'amplitude': float(values[4]),
        'battery': int(values[5]),
        'mac': values[6],
        'packet_seq': int(values[7]),
        'packet_index': int(values[8])
        }

    except ValueError:
        return None

def main():
    while True:
        receive_readings(ser)

if __name__ == '__main__':
    main()
