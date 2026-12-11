from flask import Flask
from flask_sqlalchemy import SQLAlchemy
import sqlalchemy as sql

from datetime import datetime
from pathlib import Path

BASE_DIR = Path(__file__).resolve().parent
INSTANCE_PATH = BASE_DIR / 'instance'
INSTANCE_PATH.mkdir(exist_ok=True)
DB_PATH = INSTANCE_PATH / "database.db"

app = Flask(__name__)
app.config['SQLALCHEMY_DATABASE_URI'] = f'sqlite:///{DB_PATH}'

db = SQLAlchemy(app)


# Tabeller der ikke bruges er kommenteret ud | Error og Event bruges ikke endnu 

class Blade(db.Model):
    __tablename__ = 'blades'

    id = sql.Column(sql.Integer, primary_key=True)
    devices = db.relationship('Device', back_populates='blade')

class Device(db.Model):
    __tablename__ = 'devices'

    esp_id = sql.Column(sql.Integer, primary_key=True, nullable=False)
    blade_id = sql.Column(sql.Integer, sql.ForeignKey('blades.id'), nullable=False)
    mac_address = sql.Column(sql.String(17), unique=True, nullable=True)
    blade = db.relationship('Blade', back_populates='devices')

# class Measurement(db.Model):
#     __tablename__ = 'measurements'

#     id = sql.Column(sql.Integer, primary_key=True)
#     timestamp = sql.Column(sql.DateTime, default=datetime.now, nullable=False, index=True)
#     esp_id = sql.Column(sql.Integer, sql.ForeignKey('devices.esp_id'), nullable=False, index=True)
#     accel_x = sql.Column(sql.Float)
#     accel_y = sql.Column(sql.Float)
#     accel_z = sql.Column(sql.Float)

# class SineParameter(db.Model):
#     __tablename__ = 'sine_parameters'

#     id = sql.Column(sql.Integer, primary_key=True)
#     timestamp = sql.Column(sql.DateTime, default=datetime.now, nullable=False, index=True)
#     esp_id = sql.Column(sql.Integer, sql.ForeignKey('devices.esp_id'), nullable=False, index=True)
#     amplitude = sql.Column(sql.Float, nullable=False)
#     angular_frequency = sql.Column(sql.Float, nullable=False)
#     phase = sql.Column(sql.Float, nullable=False, default=0.0)
#     k = sql.Column(sql.Float, nullable=False, default=0.0)
#     # sample_rate = sql.Column(sql.Float)
#     # sample_size = sql.Column(sql.Integer)

class Peak(db.Model):
    __tablename__ = 'peaks'

    id = sql.Column(sql.Integer, primary_key=True)
    timestamp = sql.Column(sql.DateTime, default=datetime.now, nullable=False, index=True)
    esp_id = sql.Column(sql.Integer, sql.ForeignKey('devices.esp_id'), nullable=False, index=True)
    frequency = sql.Column(sql.Float, nullable=False)
    amplitude = sql.Column(sql.Float, nullable=False)
    source_mac = sql.Column(sql.Text, nullable=False)
    sensor_ms = sql.Column(sql.Integer, nullable=False)

class BatteryPercentage(db.Model):
    __tablename__ = 'battery'

    id = sql.Column(sql.Integer, primary_key=True)
    timestamp = sql.Column(sql.DateTime, default=datetime.now, nullable=False)
    esp_id = sql.Column(sql.Integer, sql.ForeignKey('devices.esp_id'), nullable=False, index=True)
    battery = sql.Column(sql.Float)
    # voltage = sql.Column(sql.Float)

class Error(db.Model):
    __tablename__ = 'errors'

    id = sql.Column(sql.Integer, primary_key=True)
    timestamp = sql.Column(sql.DateTime, default=datetime.now, nullable=False)
    esp_id = sql.Column(sql.Integer, sql.ForeignKey('devices.esp_id'))
    error = sql.Column(sql.Text, nullable=False)
    error_description = sql.Column(sql.Text)

class Event(db.Model):
    __tablename__ = 'events'

    id = sql.Column(sql.Integer, primary_key=True)
    timestamp = sql.Column(sql.DateTime, default=datetime.now, nullable=False)
    blade_id = sql.Column(sql.Integer, sql.ForeignKey('blades.id'), nullable=False)
    blade_status = sql.Column(sql.Text)


# VIGTIGT! Hvis vi skal bruge ForeignKeys, skal vi enable PRAGMA foreign_keys

from sqlalchemy import event
from sqlalchemy.engine import Engine

@event.listens_for(Engine, 'connect')
def enable_sqlite_foreign_keys(dbapi_connection, connection_record):
    cursor = dbapi_connection.cursor()
    cursor.execute('PRAGMA foreign_keys=ON')
    cursor.close()
