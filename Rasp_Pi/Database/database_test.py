from database_specification import app, db
import database_functions as dbf

if __name__ == '__main__':
    with app.app_context():
        db.create_all()
        # blade = dbf.add_blade()
        # sensor = dbf.add_sensor(blade_id=blade.id, esp_id=7)

        # dbf.add_measurement(sensor.id, 3, 4, 1)

        dbf.add_sine_parameters(1, 2, 3, 4, 5)

        data = dbf.get_sine_parameters(1)

        print(data)
        