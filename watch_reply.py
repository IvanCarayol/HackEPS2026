import json


def with_memory_event(reply, event):
    """Put a compact event in the text Brain forwards to the watch."""
    if event is None:
        return reply

    event = dict(event)
    for field in ("text", "lines"):
        if field in event:
            event[field] = event[field].encode("utf-8")[:144].decode("utf-8", errors="ignore")

    def packet():
        return "\n[[MEM1:" + json.dumps(event, ensure_ascii=False, separators=(",", ":")) + "]]"

    suffix = packet()
    if len((reply + suffix).encode("utf-8")) > 401:
        for field in ("text", "lines"):
            if field in event:
                event[field] = event[field][:40]
        suffix = packet()
    if len((reply + suffix).encode("utf-8")) > 401 and event.get("kind") == "order":
        event.pop("lines", None)
        suffix = packet()
    if len((reply + suffix).encode("utf-8")) > 401 and event.get("kind") == "order_batch":
        parts = [list(part) for part in event["orders"]]
        event["orders"] = parts
        for part in parts:
            if len(part) > 2:
                part.pop()
            suffix = packet()
            if len((reply + suffix).encode("utf-8")) <= 401:
                break
    if len((reply + suffix).encode("utf-8")) > 401:
        return reply
    return reply + suffix
