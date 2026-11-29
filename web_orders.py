import json
from contextlib import closing, contextmanager
from pathlib import Path
import sqlite3


DATABASE = Path(__file__).with_name("web_orders.sqlite3")


@contextmanager
def order_database():
    with closing(sqlite3.connect(DATABASE)) as connection, connection:
        connection.execute("""
            CREATE TABLE IF NOT EXISTS web_orders (
                device_id TEXT NOT NULL,
                order_id TEXT NOT NULL,
                data TEXT NOT NULL,
                PRIMARY KEY (device_id, order_id)
            )
        """)
        yield connection


def save_order(device_id, result):
    order = result.get("pedido") if isinstance(result, dict) else None
    if not isinstance(order, dict) or order.get("pedido_id") is None:
        return
    with order_database() as connection:
        connection.execute(
            "INSERT OR REPLACE INTO web_orders VALUES (?, ?, ?)",
            (device_id, str(order["pedido_id"]), json.dumps(order, ensure_ascii=False)),
        )


def load_orders(device_id):
    with order_database() as connection:
        rows = connection.execute(
            "SELECT data FROM web_orders WHERE device_id = ?", (device_id,)
        ).fetchall()
    orders = [json.loads(row[0]) for row in rows]
    return sorted(orders, key=lambda order: order.get("fecha_pedido") or "", reverse=True)
