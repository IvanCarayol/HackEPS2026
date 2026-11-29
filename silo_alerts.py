import logging
from datetime import datetime
from threading import Thread
from time import sleep, time

import requests

from agent_input import MADRID
from web_orders import order_database


def connect_alerts(connection):
    connection.execute("""
        CREATE TABLE IF NOT EXISTS silo_alerts (
            device TEXT, farm TEXT, silo TEXT, expires REAL,
            status TEXT, reminder TEXT,
            PRIMARY KEY (device, farm, silo)
        )
    """)


def activate(device, farm, silo, hours):
    now = time()
    with order_database() as connection:
        connect_alerts(connection)
        connection.execute("""
            INSERT INTO silo_alerts VALUES (?, ?, ?, ?, 'pending', NULL)
            ON CONFLICT(device, farm, silo) DO UPDATE SET
                expires = excluded.expires, status = 'pending', reminder = NULL
            WHERE silo_alerts.status = 'pending'
               OR (silo_alerts.expires <= ? AND silo_alerts.status IN ('scheduled', 'expired'))
        """, (device, farm, silo, now + hours * 3600, now))
        row = connection.execute("""
            SELECT expires, status, reminder FROM silo_alerts
            WHERE device = ? AND farm = ? AND silo = ?
        """, (device, farm, silo)).fetchone()
    return {"expires": datetime.fromtimestamp(row[0], MADRID).isoformat(),
            "status": row[1], "reminder_id": row[2]}


def farm_alerts(device, farm):
    with order_database() as connection:
        connect_alerts(connection)
        rows = connection.execute("""
            SELECT silo, status, reminder FROM silo_alerts WHERE device = ? AND farm = ?
        """, (device, farm))
        return {silo: {"status": status, "reminder_id": reminder}
                for silo, status, reminder in rows}


def process_alerts(device, create_reminder, now=None):
    now = time() if now is None else now
    with order_database() as connection:
        connect_alerts(connection)
        due = connection.execute("""
            SELECT farm, silo, expires FROM silo_alerts
            WHERE device = ? AND status = 'pending' AND expires < ?
        """, (device, now + 48 * 3600)).fetchall()
    for farm, silo, expires in due:
        key = (device, farm, silo, expires)
        scheduled = datetime.fromtimestamp(expires, MADRID).replace(second=0, microsecond=0)
        status = "sending" if scheduled.timestamp() > now else "expired"
        with order_database() as connection:
            claimed = connection.execute("""
                UPDATE silo_alerts SET status = ? WHERE device = ? AND farm = ?
                AND silo = ? AND expires = ? AND status = 'pending'
            """, (status, *key)).rowcount
        if not claimed or status == "expired":
            continue
        reminder = None
        try:
            result = create_reminder(
                text=f"Previsión de agotamiento de pienso en el silo {silo} de {farm}.",
                scheduled_at=scheduled.strftime("%Y-%m-%d %H:%M"),
                tone="tono2",
                metadata={"source": "silo_forecast", "farm": farm, "silo": silo},
            )
            reminder = str(result["reminder"]["reminder_id"] or "")
        except (requests.RequestException, ValueError, KeyError, TypeError):
            logging.getLogger(__name__).exception("No se pudo verificar el aviso del silo")
        with order_database() as connection:
            connection.execute("""
                UPDATE silo_alerts SET status = ?, reminder = ?
                WHERE device = ? AND farm = ? AND silo = ? AND expires = ?
            """, ("scheduled" if reminder else "uncertain", reminder, *key))


def start_worker(device, create_reminder, logger):
    def run():
        while True:
            try:
                process_alerts(device, create_reminder)
            except Exception:
                logger.exception("Error al revisar los avisos de silos")
            sleep(30)

    Thread(target=run, daemon=True, name="silo-alerts").start()
