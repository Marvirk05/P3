# Ved ikke om det giver mening at bruge denne class endnu, så lader den bare stå indtil videre

class SensorHandle:
    def __init__(self, sensor_id: int, esp_id: int):
        self.sensor_id = sensor_id
        self.esp_id = esp_id
        