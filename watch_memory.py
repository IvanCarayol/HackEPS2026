import json
import sqlite3
from contextlib import closing


class OrderArchive:
    """Stores the summaries of orders confirmed by Brain."""

    def __init__(self, path):
        self.path = path

    def connect(self):
        connection = sqlite3.connect(self.path)
        connection.execute(
            """CREATE TABLE IF NOT EXISTS watch_orders (
                device TEXT NOT NULL,
                id INTEGER NOT NULL,
                summary TEXT NOT NULL,
                PRIMARY KEY (device, id)
            )"""
        )
        connection.execute(
            """CREATE TABLE IF NOT EXISTS hidden_reminders (
                device TEXT NOT NULL,
                id TEXT NOT NULL,
                PRIMARY KEY (device, id)
            )"""
        )
        return connection

    def save(self, device, order):
        summary = {
            "id": str(order["pedido_id"]),
            "farm": order["granja"],
            "date": order["fecha_pedido"],
            "lot": order["lote_granja"],
            "kilos": order["kilos_totales"],
            "lines": ", ".join(
                f"{line['pienso']}: {line['kilos']:g} kg / silo {line['silo']}"
                for line in order["lineas"]
            )[:180],
        }
        with closing(self.connect()) as connection, connection:
            connection.execute(
                "INSERT OR REPLACE INTO watch_orders VALUES (?, ?, ?)",
                (device, order["pedido_id"], json.dumps(summary)),
            )

    def recent(self, device):
        with closing(self.connect()) as connection:
            rows = connection.execute(
                "SELECT summary FROM watch_orders WHERE device = ? ORDER BY id DESC LIMIT 10",
                (device,),
            )
            return [json.loads(row[0]) for row in rows]

    def hidden_reminders(self, device):
        with closing(self.connect()) as connection:
            rows = connection.execute("SELECT id FROM hidden_reminders WHERE device = ?", (device,))
            return {row[0] for row in rows}

    def hide_reminder(self, device, reminder_id):
        with closing(self.connect()) as connection, connection:
            connection.execute(
                "INSERT OR IGNORE INTO hidden_reminders VALUES (?, ?)", (device, reminder_id)
            )
