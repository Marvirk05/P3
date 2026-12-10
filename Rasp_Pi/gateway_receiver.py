import serial
from threading import Thread

from Database.database_specification import app, db

PORT = '/dev/ttyUSB0'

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

def receive_readings(connection: serial.Serial):
    while True:
        line = connection.readline().decode('utf-8').strip()

        if not line:
            continue

        values = line.split(',')
        measurement = parse_measurement(values)

        if measurement is None:
            print('Invalid data')
            continue

        print(measurement)

def main():
    receiver_thread = Thread(target=receive_readings, args=connection, daemon=True)

    with app.app_context():
        db.create_all()

    receiver_thread.start()
    
    try:
        with serial.Serial(
            port=PORT, # COMX på Windows
            baudrate=115200,
            timeout=1
        ) as connection:

            print('Waiting for measurements...')

            receive_readings(connection)

    except serial.SerialException as e:
        print(f'Serial connection error: {e}')

    except KeyboardInterrupt:
        print('\nReceiver stopped.')

if __name__ == '__main__':
    main()
