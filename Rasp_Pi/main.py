import serial, time
from sqlalchemy.exc import SQLAlchemyError

from Database.database_specification import app, db, Blade, Device
from Database.database_functions import commit, get_device_by_esp_id, add_peak, add_device, add_blade, add_battery_reading

PORT = '/dev/ttyUSB0'
BAUD_RATE = 115200

def parse_measurement(values):
    if len(values) != 11 or values[0] != 'M':
        return None

    try:
        return {
        'device_nr': int(values[1]),
        'time': int(values[2]),
        'peaks': [
            {
                'frequency': float(values[3]),
                'amplitude': float(values[4])
            },
            {
                'frequency': float(values[5]),
                'amplitude': float(values[6])
            }
        ],
        'battery': int(values[7]),
        'mac': values[8],
        'packet_seq': int(values[9]),
        'packet_index': int(values[10])
        }

    except ValueError:
        return None

def store_measurement(measurement: dict):
    with app.app_context():
        device: Device = get_device_by_esp_id(measurement['device_nr'])
        
        if device is None:
            print(f"Unknown device {measurement['device_nr']}\nMeasurement not stored.")
            return

        if device.mac_address is None:
            device.mac_address = measurement['mac']
            commit()
            print(f'Registered MAC {device.mac_address} for ESP {device.esp_id}')

        elif device.mac_address.lower() != measurement['mac'].lower():
            print(f'MAC mismatch for ESP {device.esp_id}: '
                  f'Expected {device.mac_address}, receiver {measurement['mac']}')
            return

        for peak in measurement['peaks']:
            add_peak(device.esp_id, peak['frequency'], peak['amplitude'], measurement['mac'], measurement['time'])
        
        add_battery_reading(device.esp_id, measurement['battery'])
        
        for i, peak in enumerate(measurement['peaks'], start=1):
            print(f"Stored: device_nr: {measurement['device_nr']}, "
                f"Peak {i}:"
                f"Frequency: {peak['frequency']} Hz, "
                f"Amplitude: {peak['amplitude']} g, "
                f"Battery: {measurement['battery']} %"
            )

def handle_line(line: str):
    if not line.startswith('M,'):
        # if line:
        #     print(f'gateway: {line}') # Giver fejl, hvis den er startet midt i en måling (kan kommenteres ud, eller ses bort fra)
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

        # print(f'RAW: {raw!r}') # for testing
        
        if not raw.endswith(b'\n'):
            continue

        line = raw.decode('utf-8', errors='replace').strip()

        if not line.startswith('M,'):
            continue

        handle_line(line)

def initialize_database():
    with app.app_context():
        db.create_all()

        blade = Blade.query.order_by(Blade.id.asc()).first()

        if blade is None:
            add_blade()
            blade = Blade.query.order_by(Blade.id.asc()).first()

        for esp_id in (1, 2, 3):
            device = get_device_by_esp_id(esp_id)

            if device is None:
                add_device(blade.id, esp_id)
                print(f'Created device: ESP {esp_id}')
            else:
                print(f'Device already exists: ESP {esp_id}')

def main():
    initialize_database()

    while True:
        try:
            with serial.Serial(PORT, BAUD_RATE, exclusive=True, timeout=1) as ser: # exclusive=True virker kun på linux (giver fejl på windows)
                time.sleep(0.5)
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
