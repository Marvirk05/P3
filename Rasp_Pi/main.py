from os import read
import queue
import serial
from threading import Thread

from Database.database_specification import app, db
from Database.database_functions import *

PORT = "/dev/ttyUSB0"

def parse_gateway_line(line):
    '''Gets Data from the gateway, Parses it(to convert raw data to usable format) and returns a dictionary with the parsed values, or None if the line is invalid.
    '''
    
    fields = line.strip().split(',') #removes whitespaces and splits by comma
    
    if len(fields) == 9:   
        if fields[0] == "M": #each measurement should start with "M"
            try:
                return {
                    "esp_id": int(fields[1]),
                    "frequency": float(fields[3]),
                    "amplitude": float(fields[4])
                }
            except ValueError:
                return None
    return None

def receive_readings(connection, readings):
    '''Receives readings from the gateway via the given connection and puts the parsed readings into the readings queue.
    '''

    while True:
        raw_line = connection.readline() #asks the gateway for a new line of data and stores it
        decoded_line = raw_line.decode('utf-8', errors='replace') #decodes raw bytes to text, utf-8 encoding, replaces errors with �
        parsed = parse_gateway_line(decoded_line) #calls parse function with decoded line
        
        if parsed:
            readings.put(parsed)#adds parsed reading to queue

def main():
    '''Main function. sets up queue and serial connection. places received readings into the database.
    '''

    readings = queue.Queue()
    connection = serial.Serial(PORT, 115200, timeout=1) #opens serial connection. serial port, communication speed, timeout.
    receiver_thread = Thread(target=receive_readings, args=(connection, readings), daemon=True) #runs receive_readings function in a separate thread, with 2 input args. does not wait for thread to finish
    
    with app.app_context(): #uses app context for database operations
       db.create_all()#creates all tables defined in the database models if they don't exist
    
    receiver_thread.start() 
    
    while True:
        reading = readings.get() #gets readin from queue when ready
        print_readings(reading["frequency"], reading["amplitude"])
        
        with app.app_context():
            sensor = get_sensor_by_esp_id(reading["esp_id"])
            
            if sensor is None:
                print("Sensor with ESP ID", reading["esp_id"], "not found in the database.")
                continue
            
            saved_peaks = add_peak(sensor, reading["frequency"], reading["amplitude"])
            print(saved_peaks.id)
            latest_readings = get_peaks(sensor, amount=1)
            print(latest_readings)

def print_readings(frequency, amplitude):
    print("Frequency:", frequency, "Hz")
    print("Amplitude:", amplitude, "g")

if __name__ == "__main__":
    main()
