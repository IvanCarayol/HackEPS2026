import re
from datetime import timedelta, timezone

from agent_input import MADRID, normalize
from spanish_input import spanish_integer


MONTHS = {name: month for month, name in enumerate(
    "enero febrero marzo abril mayo junio julio agosto septiembre octubre noviembre diciembre".split(), 1
)}


def _spoken_time(clause):
    digital = re.search(r"\ba la(?:s)?\s+(\d{1,2}):(\d{2})(?::(\d{2}))?", clause, re.IGNORECASE)
    if digital:
        hour, minute, second = digital.groups()
        period = normalize(clause[digital.end():])
        hour = _hour_in_period(int(hour), period)
        return f"{hour:02d}:{minute}" + (f":{second}" if second else "")

    text = normalize(clause)
    if re.search(r"\ba medianoche\b", text):
        return "00:00"
    if re.search(r"\ba mediodia\b", text):
        return "12:00"
    spoken = re.search(
        r"\ba la(?:s)? (.+?)(?: (\b(?:de la manana|de la tarde|de la noche|am|pm)\b))?(?:$| y que )",
        text,
    )
    if not spoken:
        return None
    value, period = spoken.groups()
    hour_text, _, minutes_text = value.partition(" y ")
    hour = spanish_integer(hour_text)
    if hour is None:
        hour = spanish_integer(value)
        minutes_text = ""
    minutes = {"": 0, "cuarto": 15, "media": 30}.get(minutes_text)
    if minutes is None:
        minutes = spanish_integer(minutes_text)
    if hour is None or minutes is None:
        return None
    return f"{_hour_in_period(hour, period):02d}:{minutes:02d}"


def _hour_in_period(hour, period):
    if period in {"de la tarde", "de la noche", "pm"} and hour < 12:
        hour += 12
    if period in {"de la manana", "am"} and hour == 12:
        hour = 0
    return hour


def _spoken_date(clause, text):
    numeric = re.search(r"\b(\d{4}-\d{1,2}-\d{1,2}|\d{1,2}[-/]\d{1,2}[-/]\d{4})\b", clause)
    if numeric:
        return numeric[1]
    month_names = "|".join(MONTHS)
    written = re.search(
        rf"\b(?:el (?:dia )?|dia )([a-z0-9 ]+?) de ({month_names}) de(?:l)? (\d{{4}})\b", text
    )
    if written:
        day = spanish_integer(written[1])
        if day is not None:
            return f"{written[3]}-{MONTHS[written[2]]:02d}-{day:02d}"
    return None


def natural_schedule(user_text, now):
    clause = re.split(r"\bque\b", user_text, maxsplit=1, flags=re.IGNORECASE)[0]
    text = normalize(clause)
    if re.match(r"^(?:cambia|pon|edita|sustituye) (?:el )?(?:texto|mensaje)\b", text):
        return {}
    relative = re.search(
        r"\b(?:para dentro de|dentro de|en|para) ([a-z0-9 ]+?) (minutos?|horas?|segundos?)\b", text
    )
    if relative:
        quantity, unit = relative.groups()
        count = spanish_integer(quantity)
        if count is not None and count <= 100000:
            multiplier = {"s": 1, "m": 60, "h": 3600}[unit[0]]
            seconds = count * multiplier
            extra = re.match(r" y ([a-z0-9 ]+?) (minutos?|horas?|segundos?)\b", text[relative.end():])
            if extra:
                amount = spanish_integer(extra[1])
                if amount is not None and amount <= 100000:
                    seconds += amount * {"s": 1, "m": 60, "h": 3600}[extra[2][0]]
            target = (now.astimezone(timezone.utc) + timedelta(seconds=seconds)).astimezone(MADRID)
            return {"Fecha": target.date().isoformat(), "Hora": target.strftime("%H:%M:%S")}

    result = {}
    absolute = _spoken_date(clause, text)
    day = re.search(r"(?<!de la )(?<!por la )\b(pasado manana|manana|hoy|esta tarde|esta noche)\b", text)
    if absolute:
        result["Fecha"] = absolute
    elif day:
        offset = {"pasado manana": 2, "manana": 1}.get(day[0], 0)
        result["Fecha"] = (now.date() + timedelta(days=offset)).isoformat()
    hour = _spoken_time(clause)
    if hour:
        result["Hora"] = hour
    return result


def separate_tone(text):
    match = re.search(
        r"(?:\s+(?:y\s+)?con\s+(?:el\s+)?|(?:^|[,.]\s*))(?:tono|etono)\s*"
        r"([\w\s]+?)[.!?]*$",
        text,
        re.IGNORECASE,
    )
    if not match:
        return text, None
    value = spanish_integer(match[1])
    return text[:match.start()].rstrip(" ,"), f"tono{value}" if value in (1, 2, 3) else "tono1"
