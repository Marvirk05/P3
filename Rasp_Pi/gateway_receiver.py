import serial

ser = serial.Serial(
    port='/dev/ttyUSB0', # COMX på windows
    baudrate=115200,
    timeout=1
)

print('Waiting for measurements...')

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

while True:
    line = ser.readline().decode('utf-8').strip()

    if not line:
        continue

    values = line.split(',')
    measurement = parse_measurement(values)

    if measurement is None:
        print('Invalid data')
        continue

    print(measurement)
