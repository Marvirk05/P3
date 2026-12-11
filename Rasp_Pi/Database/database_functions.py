from datetime import datetime, timedelta
import sqlalchemy as sql
from sqlalchemy.exc import SQLAlchemyError
from Database.database_specification import BatteryPercentage, Blade, Device, Peak, Error, Event, db # Measurement, SineParameter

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

def add_device(blade_id: int, esp_id: int):
    if db.session.get(Blade, blade_id) is None:
        raise ValueError(f'Blade {blade_id} does not exist!')
    device = Device(
        blade_id=blade_id, 
        esp_id=esp_id
    )
    
    db.session.add(device)
    commit()
    return device

def get_device_by_esp_id(esp_id: int):
    return db.session.execute(db.select(Device).filter_by(esp_id = esp_id)).scalar_one_or_none()

# def add_measurement(esp_id: int, accel_x: float, accel_y: float, accel_z: float, timestamp: datetime | None = None):
#     measurement = Measurement(
#         timestamp=timestamp or datetime.now(),
#         esp_id=esp_id,
#         accel_x=accel_x,
#         accel_y=accel_y,
#         accel_z=accel_z
#     )

#     db.session.add(measurement)
#     commit()
#     return measurement

# def add_multiple_measurements(esp_id: int, measurements: list[dict]):
#     """Requires that each entry in 'measurements' is a dictionary with the keys 'timestamp', 'accel_x', 'accel_y', 'accel_z'
#     """
#     # Kan være den skal laves lidt om så den fungerer bedre sammen med 'add_measurement'
#     # Evt. skal den laves så den selv tilføjer timestamps
    
#     db.session.add_all(Measurement(esp_id=esp_id, **measurement) for measurement in measurements)
#     commit()
#     return

# def add_sine_parameters(esp_id: int, amplitude: float, angular_frequency: float, phase: float, k: float, timestamp: datetime | None = None):
#     sample = SineParameter(
#         timestamp=timestamp or datetime.now(),
#         esp_id=esp_id,
#         amplitude=amplitude,
#         angular_frequency=angular_frequency,
#         phase=phase,
#         k=k
#     )

#     db.session.add(sample)
#     commit()
#     return sample

def add_peak(esp_id: int, frequency: float, amplitude: float, source_mac: str, source_time: int, timestamp: datetime | None = None):
    sample = Peak(
        timestamp = timestamp or datetime.now(),
        esp_id=esp_id,
        frequency=frequency,
        amplitude=amplitude,
        source_mac=source_mac,
        sensor_ms=source_time
    )

    db.session.add(sample)
    commit()
    return sample

def add_battery_reading(esp_id: int, percent: float, timestamp: datetime | None = None): # voltage: float
    reading = BatteryPercentage(
        timestamp=timestamp or datetime.now(),
        esp_id=esp_id,
        battery=percent,
        # voltage=voltage
    )

    db.session.add(reading)
    commit()
    return reading

def add_error(esp_id: int, error: str, error_description: str, timestamp: datetime | None = None):
    entry = Error(
        timestamp=timestamp or datetime.now(),
        esp_id=esp_id,
        error=error,
        error_description=error_description
    )

    db.session.add(entry)
    commit()
    return entry

def add_event(blade_id: int, blade_status: str, timestamp: datetime | None = None):
    entry = Event(
        timestamp=timestamp or datetime.now(),
        blade_id=blade_id,
        blade_status=blade_status
    )

    db.session.add(entry)
    commit()
    return entry

# def get_measurements(esp_id: int, start: datetime | None = None, end: datetime | None = None, limit: int | None = 1000):
#     """Returns measurements in a given time interval 
    
#     If end & start == None, timeinterval is the last hour. If end == None, picks datetime.now()
#     """
    
#     if end is None:
#         end = datetime.now()
#     if start is None:
#         start = end - timedelta(hours=1)
    
#     query = (
#         sql.select(Measurement.timestamp, Measurement.accel_x, Measurement.accel_y, Measurement.accel_z)
#         .where(Measurement.esp_id == esp_id)
#         .where(Measurement.timestamp >= start)
#         .where(Measurement.timestamp < end)
#         .order_by(Measurement.timestamp)
#         .limit(limit)
#     )

#     return db.session.execute(query).all() # Kan tilføje .scalars() for at få hvert element for sig, og altså ikke i en tuple

# def get_sine_parameters(esp_id: int, start: datetime | None = None, end: datetime | None = None, limit: int | None = 1000):
#     """Returns a tuple of sine parameters in a given time interval

#     If end & start == None, timeinterval is the last hour. If end == None, picks datetime.now()
#     """
    
#     if end == None:
#             end = datetime.now()
#     if start == None:
#         start = end - timedelta(hours=1)

#     query = (
#         sql.select(SineParameter.timestamp, SineParameter.amplitude, SineParameter.angular_frequency, SineParameter.phase, SineParameter.k)
#         .where(SineParameter.esp_id == esp_id)
#         .where(SineParameter.timestamp >= start)
#         .where(SineParameter.timestamp < end)
#         .order_by(SineParameter.timestamp.desc)
#         .limit(limit)
#     )

#     return db.session.execute(query).all()

def get_peaks(esp_id: int, amount: int):
    """Returns a given number of peaks (amount) from latest data, sorted from oldest to most recent
    """
    query = (
        sql.select(Peak.esp_id, Peak.frequency, Peak.amplitude)
        .where(Peak.esp_id == esp_id)
        .order_by(Peak.id.desc)
        .limit(amount)
    )

    result = db.session.execute(query).all()

    return result[::-1]

# def get_latest_measurement(esp_id: int): # Timestamp giver år, måned, dag, time, min, sek, ms (skal måske laves lidt pænere)
#     query = (
#         sql.select(Measurement.timestamp, Measurement.accel_x, Measurement.accel_y, Measurement.accel_z) 
#         .where(Measurement.esp_id == esp_id)
#         .order_by(Measurement.timestamp.desc())
#         .limit(1)
#     )

#     return db.session.execute(query).first()

def get_latest_battery(esp_id: int):
    query = (
        sql.select(BatteryPercentage.timestamp, BatteryPercentage.battery)
        .where(BatteryPercentage.esp_id == esp_id)
        .order_by(BatteryPercentage.timestamp.desc())
        .limit(1)
    )

    return db.session.execute(query).first()

def find_low_battery(threshold: float, max_age: timedelta | None = None):
    """
    Returns sensor_id, battery percentage, and a timestamp of devices with battery percentage lower than or equal to the given threshold.

    max_age: If given, only readings newer than this are considered. Sensors without a reading in that period are left out.
    """
    
    latest_query = sql.select(BatteryPercentage.esp_id, sql.func.max(BatteryPercentage.timestamp).label('latest'))

    if max_age is not None:
        latest_query = latest_query.where(BatteryPercentage.timestamp >= datetime.now() - max_age)
    
    latest = latest_query.group_by(BatteryPercentage.esp_id).subquery()

    query = (
        sql.select(BatteryPercentage.esp_id, BatteryPercentage.battery, BatteryPercentage.timestamp)
        .join(latest, sql.and_(BatteryPercentage.esp_id == latest.c.sensor_id, BatteryPercentage.timestamp == latest.c.latest,))
        .where(BatteryPercentage.battery <= threshold)
        .order_by(BatteryPercentage.battery)
    )

    return db.session.execute(query).all()

def get_errors(esp_id: int, start: datetime | None = None, end: datetime | None = None):
    """Returns errors in a given time period (last 24 hours if empty)
    """
    
    if end is None:
            end = datetime.now()
    if start is None:
        start = end - timedelta(hours=24)

    query = (
        sql.select(Error.error, Error.error_description)
        .where(Error.esp_id == esp_id)
        .where(Error.timestamp >= start)
        .where(Error.timestamp < end)
        .order_by(Error.timestamp)
    )

    return db.session.execute(query).all()

def get_events(blade_id: int, start: datetime | None = None, end: datetime | None = None):
    if end is None:
            end = datetime.now()
    if start is None:
        start = end - timedelta(hours=1)

    query = (
        sql.select(Event.blade_status)
        .where(Event.blade_id == blade_id)
        .where(Event.timestamp >= start)
        .where(Event.timestamp < end)
        .order_by(Event.timestamp)
    )

    return db.session.execute(query).all()
