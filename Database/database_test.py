from database_specification import app, db
from database_functions import add_blade, add_measurement, add_sensor

if __name__ == '__main__':
    with app.app_context():
        db.create_all()
        blade = add_blade()
        sensor = add_sensor(blade_id=blade.id, esp_id=7)
        add_measurement(sensor.id, 0.1, 0.0, 9.8)

        add_measurement(1, 0.5, 6.0, 10.8)