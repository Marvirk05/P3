from flask import Flask
from flask_sqlalchemy import SQLAlchemy
# from flask_restful import Resource, Api, reqparse, fields, marshal_with, abort
import sqlalchemy as sql
# from datetime import datetime
from pathlib import Path

BASE_DIR = Path(__file__).resolve().parent

INSTANCE_PATH = BASE_DIR / 'instance'
INSTANCE_PATH.mkdir(exist_ok=True)

DB_PATH = INSTANCE_PATH / "database.db"

app = Flask(__name__, instance_relative_config=True)
app.config['SQLALCHEMY_DATABASE_URI'] = f'sqlite:///{DB_PATH}'

db = SQLAlchemy(app)

###############################################################################################################
########################## Defining tables(classes), their columns and relationships ##########################
###############################################################################################################

class BladeData(db.Model):
    __tablename__ = 'blade_data'
    sensor_id = sql.Column(sql.Integer, primary_key=True)
    blade_id = sql.Column(sql.Integer)
    pos_x = sql.Column(sql.Float)
    pos_y = sql.Column(sql.Float)
    pos_z = sql.Column(sql.Float)

