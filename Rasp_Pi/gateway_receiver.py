import serial, time
from sqlalchemy.exc import SQLAlchemyError

from Database.database_specification import app, db
from Database.database_functions import get_device_by_esp_id, add_peak, add_device, add_blade

PORT = '/dev/ttyUSB0'
BAUD_RATE = 115200

# ser = serial.Serial(
#     port=PORT, # COMX på Windows
#     baudrate=115200,
#     timeout=1
# )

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

def store_measurement(measurement: dict):
    with app.app_context():
        device = get_device_by_esp_id(measurement['device_nr'])
        
        if device is None:
            print(f'Unknown device {measurement['device_nr']}\nMeasurement not stored.')
            return

        add_peak(device, measurement['frequency'], measurement['amplitude'], measurement['mac'], measurement['time'])
        print(f'Stored: device_nr: {measurement['device_nr']}, '
              f'Frequency: {measurement["frequency"]} Hz, '
              f'Amplitude: {measurement["amplitude"]} g')

def handle_line(line: str):
    if not line.startswith('M,'):
        if line:
            print(f'gateway: {line}') # Giver fejl, hvis den er startet midt i en måling (kan kommenteres ud, eller ses bort fra)
        return

    values = line.split(',')
    measurement = parse_measurement(values)
    
    if measurement is None:
        print(f'Invalid measurement line: {line!r}')
        return

    try:
        store_measurement(measurement)
    except SQLAlchemyError as e:
        print(f'Database error: {e}')

def receive_readings(connection: serial.Serial):
    while True:
        raw = connection.readline()
        
        if not raw.endswith(b'\n'):
            continue

        line = raw.decode('utf-8', errors='replace').strip()

        handle_line(line)

def main():
    with app.app_context():
        db.create_all()
        add_blade()
        add_device(1, 1)

    while True:
        try:
            with serial.Serial(PORT, BAUD_RATE, timeout=1) as ser:
                ser.reset_input_buffer()
                receive_readings(ser)
        except serial.SerialException as e:
            print(f'Serial error: {e}. Retrying in 5 seconds.')
            time.sleep(5)

if __name__ == '__main__':
    try:
        main()
    except KeyboardInterrupt:
        print('\nReceiver stopped.')
