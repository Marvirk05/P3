from database_specification import app, db
import database_functions as dbf

if __name__ == '__main__':
    with app.app_context():
        db.create_all()
        blade = dbf.add_blade()
        sensor = dbf.add_sensor(blade_id=blade.id, esp_id=7)
        dbf.add_measurement(1, 0.1, 0.0, 9.8)

        dbf.add_measurement(1, 0.5, 6.0, 10.8)

        measurements = dbf.get_measurements(1)
        print(measurements)
        latest = dbf.get_latest_measurement(1)
        print()
        print(latest)
        