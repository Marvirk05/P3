import serial, time
from Database.database_functions import add_peaks, get_sensor_by_esp_id

PORT = '/dev/ttyUSB0'
BAUD_RATE = 115200
