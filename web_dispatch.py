import json
from datetime import datetime, timezone
from hashlib import sha256

from web_orders import order_database


CAPACITY_KG = 10000


def dispatch_plan(device, orders, dispatch_id=None):
    with order_database() as connection:
        connection.execute("""
            CREATE TABLE IF NOT EXISTS web_dispatches (
                device TEXT, id TEXT, data TEXT, PRIMARY KEY (device, id)
            )
        """)
        connection.execute("BEGIN IMMEDIATE")
        sent = [
            json.loads(row[0]) for row in connection.execute(
                "SELECT data FROM web_dispatches WHERE device = ? ORDER BY rowid DESC", (device,)
            )
        ]
        if dispatch_id is not None and any(truck["id"] == dispatch_id for truck in sent):
            return True
        assigned = {}
        for truck in sent:
            for line in truck["lines"]:
                key = (line["order"], line["index"])
                assigned[key] = assigned.get(key, 0) + line["grams"]

        trucks = []
        truck = {"grams": 0, "lines": []}
        for order in sorted(orders, key=lambda item: (item["fecha_pedido"].replace("-", ""), str(item["pedido_id"]))):
            order_id = str(order["pedido_id"])
            for index, line in enumerate(order["lineas"]):
                remaining = round(float(line["kilos"]) * 1000) - assigned.get((order_id, index), 0)
                while remaining > 0:
                    amount = min(remaining, CAPACITY_KG * 1000 - truck["grams"])
                    truck["grams"] += amount
                    truck["lines"].append({
                        "order": order_id, "index": index, "farm": order["granja"],
                        "feed": line["pienso"], "silo": line.get("silo"), "grams": amount,
                    })
                    remaining -= amount
                    if truck["grams"] == CAPACITY_KG * 1000:
                        trucks.append(truck)
                        truck = {"grams": 0, "lines": []}
        if truck["lines"]:
            trucks.append(truck)
        for slot, truck in enumerate(trucks):
            signature = [len(sent), slot, truck["lines"]]
            truck["id"] = sha256(json.dumps(signature, sort_keys=True).encode()).hexdigest()
        if dispatch_id is None:
            return {"capacity_kg": CAPACITY_KG, "trucks": trucks, "sent": sent}
        truck = next((truck for truck in trucks if truck["id"] == dispatch_id), None)
        if truck is None:
            return False
        truck["sent_at"] = datetime.now(timezone.utc).isoformat()
        connection.execute(
            "INSERT INTO web_dispatches VALUES (?, ?, ?)", (device, dispatch_id, json.dumps(truck))
        )
        return True
