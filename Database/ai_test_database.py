"""Tests for the database functions.

Run from the folder containing the project files with:

    python -m unittest test_database -v

NOTE: The tests use the same database file as the rest of the project and
drop and recreate all tables before and after every test. Any existing data
in the file is deleted.
"""

import inspect
import unittest
from datetime import datetime, timedelta

import sqlalchemy as sql
from sqlalchemy.exc import IntegrityError

import database_functions as f
from database_specification import Event, Measurement, app, db

# The function was originally named with a typo ('multipe').
add_multiple = (getattr(f, 'add_multiple_measurements', None)
                or getattr(f, 'add_multipe_measurements'))


def accel(rows):
    """Returns the last three columns (x, y, z) of each row as tuples.

    Works whether or not the query also returns the timestamp.
    """
    return [tuple(row)[-3:] for row in rows]


def add_battery(sensor_id, percent, timestamp):
    """Adds a battery reading, passing voltage only if the function has it."""
    kwargs = dict(sensor_id=sensor_id, percent=percent, timestamp=timestamp)
    if 'voltage' in inspect.signature(f.add_battery_reading).parameters:
        kwargs['voltage'] = 3.7
    return f.add_battery_reading(**kwargs)


class DatabaseTestCase(unittest.TestCase):
    """Gives every test an empty database and an active app context."""

    def setUp(self):
        self.ctx = app.app_context()
        self.ctx.push()
        db.drop_all()
        db.create_all()

    def tearDown(self):
        db.session.remove()
        db.drop_all()
        self.ctx.pop()

    def make_sensor(self, esp_id=1):
        blade = f.add_blade()
        return f.add_sensor(blade.id, esp_id)


class TestSetup(DatabaseTestCase):
    def test_foreign_keys_are_enforced(self):
        with self.assertRaises(IntegrityError):
            f.add_measurement(999, 1.0, 2.0, 3.0)

    def test_session_works_after_failed_commit(self):
        with self.assertRaises(IntegrityError):
            f.add_measurement(999, 1.0, 2.0, 3.0)
        blade = f.add_blade()  # Fails if the session was not rolled back.
        self.assertIsNotNone(blade.id)

    def test_add_sensor_to_unknown_blade_raises(self):
        with self.assertRaises(ValueError):
            f.add_sensor(blade_id=999, esp_id=1)

    def test_get_sensor_by_esp_id(self):
        sensor = self.make_sensor(esp_id=7)
        found = f.get_sensor_by_esp_id(7)
        self.assertEqual(found.id, sensor.id)

    def test_get_sensor_by_unknown_esp_id_returns_none(self):
        self.assertIsNone(f.get_sensor_by_esp_id(123))


class TestMeasurements(DatabaseTestCase):
    def setUp(self):
        super().setUp()
        self.sensor = self.make_sensor()
        self.base = datetime(2026, 1, 1, 12, 0, 0)

    def test_measurements_are_returned_oldest_first(self):
        s = self.sensor.id
        f.add_measurement(s, 3.0, 3.0, 3.0, self.base + timedelta(minutes=2))
        f.add_measurement(s, 1.0, 1.0, 1.0, self.base)
        f.add_measurement(s, 2.0, 2.0, 2.0, self.base + timedelta(minutes=1))

        rows = f.get_measurements(s, self.base,
                                  self.base + timedelta(minutes=10))
        self.assertEqual(accel(rows),
                         [(1.0, 1.0, 1.0), (2.0, 2.0, 2.0), (3.0, 3.0, 3.0)])

    def test_start_is_inclusive_and_end_is_exclusive(self):
        s = self.sensor.id
        for i in range(3):
            f.add_measurement(s, float(i), 0.0, 0.0,
                              self.base + timedelta(minutes=i))

        rows = f.get_measurements(s, self.base,
                                  self.base + timedelta(minutes=2))
        self.assertEqual(accel(rows), [(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)])

    def test_default_interval_is_the_last_hour(self):
        s = self.sensor.id
        now = datetime.now()
        f.add_measurement(s, 1.0, 0.0, 0.0, now - timedelta(hours=2))
        f.add_measurement(s, 2.0, 0.0, 0.0, now - timedelta(minutes=30))
        f.add_measurement(s, 3.0, 0.0, 0.0, now - timedelta(minutes=5))

        rows = f.get_measurements(s)
        self.assertEqual(accel(rows), [(2.0, 0.0, 0.0), (3.0, 0.0, 0.0)])

    def test_limit_returns_the_oldest_measurements(self):
        s = self.sensor.id
        for i in range(5):
            f.add_measurement(s, float(i), 0.0, 0.0,
                              self.base + timedelta(minutes=i))

        rows = f.get_measurements(s, self.base,
                                  self.base + timedelta(minutes=10), limit=3)
        self.assertEqual([r[0] for r in accel(rows)], [0.0, 1.0, 2.0])

    def test_only_the_requested_sensor_is_returned(self):
        other = self.make_sensor(esp_id=2)
        f.add_measurement(self.sensor.id, 1.0, 1.0, 1.0, self.base)
        f.add_measurement(other.id, 9.0, 9.0, 9.0, self.base)

        rows = f.get_measurements(self.sensor.id, self.base,
                                  self.base + timedelta(minutes=1))
        self.assertEqual(accel(rows), [(1.0, 1.0, 1.0)])

    def test_latest_measurement(self):
        s = self.sensor.id
        f.add_measurement(s, 1.0, 1.0, 1.0, self.base)
        f.add_measurement(s, 2.0, 2.0, 2.0, self.base + timedelta(minutes=1))

        row = f.get_latest_measurement(s)
        self.assertEqual(tuple(row)[-3:], (2.0, 2.0, 2.0))

    def test_latest_measurement_without_data_returns_none(self):
        self.assertIsNone(f.get_latest_measurement(self.sensor.id))

    def test_add_multiple_measurements(self):
        samples = [
            {'timestamp': self.base + timedelta(seconds=i),
             'accel_x': float(i), 'accel_y': 0.0, 'accel_z': 0.0}
            for i in range(4)
        ]
        add_multiple(self.sensor.id, samples)

        count = db.session.execute(
            sql.select(sql.func.count()).select_from(Measurement)
        ).scalar()
        self.assertEqual(count, 4)


class TestSineParameters(DatabaseTestCase):
    def test_add_and_get_sine_parameters(self):
        sensor = self.make_sensor()
        now = datetime.now()
        f.add_sine_parameters(sensor.id, amplitude=2.0,
                              angular_frequency=12.5, phase=0.5, k=9.8,
                              timestamp=now - timedelta(minutes=10))
        f.add_sine_parameters(sensor.id, amplitude=3.0,
                              angular_frequency=12.4, phase=0.1, k=9.8,
                              timestamp=now - timedelta(minutes=5))

        rows = f.get_sine_parameters(sensor.id)
        self.assertEqual([tuple(r)[-4:] for r in rows],
                         [(2.0, 12.5, 0.5, 9.8), (3.0, 12.4, 0.1, 9.8)])


class TestBattery(DatabaseTestCase):
    def test_latest_battery(self):
        sensor = self.make_sensor()
        now = datetime.now()
        add_battery(sensor.id, 80.0, now - timedelta(hours=2))
        add_battery(sensor.id, 60.0, now - timedelta(hours=1))
        add_battery(sensor.id, 40.0, now - timedelta(minutes=10))

        row = f.get_latest_battery(sensor.id)
        self.assertEqual(tuple(row)[-1], 40.0)

    def test_find_low_battery_uses_latest_reading_once_per_sensor(self):
        blade = f.add_blade()
        a = f.add_sensor(blade.id, 1)
        b = f.add_sensor(blade.id, 2)
        c = f.add_sensor(blade.id, 3)
        now = datetime.now()

        # a: was fine, is now low.
        add_battery(a.id, 50.0, now - timedelta(hours=2))
        add_battery(a.id, 10.0, now - timedelta(minutes=10))
        # b: was low, has since got a new battery.
        add_battery(b.id, 5.0, now - timedelta(hours=2))
        add_battery(b.id, 80.0, now - timedelta(minutes=10))
        # c: exactly at the threshold.
        add_battery(c.id, 20.0, now - timedelta(minutes=10))

        rows = f.find_low_battery(20.0)
        # Lowest battery first, one row per sensor, b not included.
        self.assertEqual([row[0] for row in rows], [a.id, c.id])
        self.assertEqual([row[1] for row in rows], [10.0, 20.0])

    def test_find_low_battery_with_max_age(self):
        sensor = self.make_sensor()
        add_battery(sensor.id, 5.0, datetime.now() - timedelta(hours=3))

        self.assertEqual(len(f.find_low_battery(20.0)), 1)
        self.assertEqual(
            f.find_low_battery(20.0, max_age=timedelta(hours=1)), [])


class TestErrorsAndEvents(DatabaseTestCase):
    def test_add_and_get_errors(self):
        sensor = self.make_sensor()
        now = datetime.now()
        f.add_error(error='Timeout', sensor_id=sensor.id,
                    error_description='No packet received',
                    timestamp=now - timedelta(hours=1))
        f.add_error(error='Old error', sensor_id=sensor.id,
                    error_description='Too old',
                    timestamp=now - timedelta(days=2))

        rows = f.get_errors(sensor.id)  # Default: last 24 hours.
        self.assertEqual(len(rows), 1)
        self.assertIn('Timeout', tuple(rows[0]))

    def test_error_for_unknown_sensor_raises(self):
        with self.assertRaises(IntegrityError):
            f.add_error(error='Timeout', sensor_id=999,
                        error_description='No such sensor')

    def test_event_is_saved(self):
        blade = f.add_blade()
        f.add_event(timestamp=datetime.now(), blade_id=blade.id,
                    blade_status='Damaged')

        # Fails if add_event forgets to call commit().
        db.session.rollback()
        count = db.session.execute(
            sql.select(sql.func.count()).select_from(Event)
        ).scalar()
        self.assertEqual(count, 1)

    def test_get_events(self):
        blade = f.add_blade()
        now = datetime.now()
        f.add_event(timestamp=now - timedelta(minutes=10),
                    blade_id=blade.id, blade_status='Damaged')
        f.add_event(timestamp=now - timedelta(hours=5),
                    blade_id=blade.id, blade_status='Old status')

        rows = f.get_events(blade.id)  # Default: last hour.
        self.assertEqual(len(rows), 1)
        self.assertIn('Damaged', tuple(rows[0]))

    def test_event_for_unknown_blade_raises(self):
        with self.assertRaises(IntegrityError):
            f.add_event(timestamp=datetime.now(), blade_id=999,
                        blade_status='Damaged')


if __name__ == '__main__':
    unittest.main()
