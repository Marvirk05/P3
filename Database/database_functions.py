from datetime import datetime
from sqlalchemy.exc import SQLAlchemyError
from database_specification import Blade, Error, Event, Measurement, Sensor, db

def commit():
    try:
        db.session.commit()
    except SQLAlchemyError:
        db.session.rollback()
        raise

def add_blade():
    blade = Blade()
    
    db.session.add(blade)
    commit()
    return blade

def add_sensor(blade_id: int, esp_id: int):
    if db.session.get(Blade, blade_id) is None:
        raise ValueError(f'Blade {blade_id} does not exist!')
    sensor = Sensor(blade_id = blade_id, esp_id = esp_id)
    
    db.session.add(sensor)
    commit()
    return sensor

def get_sensor_by_esp_id(esp_id: int):
    return db.session.execute(db.select(Sensor).filter_by(esp_id = esp_id)).scalar_one_or_none()

def add_measurement(sensor_id: int, accel_x: float, accel_y: float, accel_z: float, timestamp: datetime | None = None):
    measurement = Measurement(
        timestamp=timestamp or datetime.now(),
        sensor_id=sensor_id,
        accel_x=accel_x,
        accel_y=accel_y,
        accel_z=accel_z
    )

    db.session.add(measurement)
    commit()
    return measurement

def add_error(timestamp: datetime, error: str, error_description: str):
    entry = Error(
        timestamp=timestamp or datetime.now(),
        error=error,
        error_description=error_description
    )

    db.session.add(entry)
    commit()
    return entry


def add_event(timestamp: datetime, blade_id: int, blade_status: str):
    entry = Event(
        timestamp=timestamp or datetime.now(),
        blade_id=blade_id,
        blade_status=blade_status
    )

    db.session.add(entry)
    commit
    return entry
