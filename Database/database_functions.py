import sqlalchemy

from database_specification import app, db
import database_specification as db_spec

def add_blade_data_to_database(sensor_id, blade_id, pos_x, pos_y, pos_z): # Muligvis også timestamps? import datetime
    try:
        with app.app_context():
            db.session.add(db_spec.BladeData(sensor_id=sensor_id, blade_id=blade_id, pos_x=pos_x, pos_y=pos_y, pos_z=pos_z))
            db.session.commit()
            return True

    except sqlalchemy.exc.IntegrityError as e:
        with app.app_context():
            db.session.rollback()
        print(str(e).replace('\n', ' '))
        return False

    except Exception as e:
        with app.app_context():
            db.session.rollback()
        print("Error: ", e)
        return False
    