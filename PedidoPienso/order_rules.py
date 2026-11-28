import re
from collections import defaultdict
from datetime import datetime, timedelta
from decimal import Decimal
from difflib import SequenceMatcher

from agent_input import madrid_now, normalize, scalar
from spanish_input import spanish_integer


class OrderError(ValueError):
    pass


SPOKEN_LETTERS = dict(zip(
    "a be ce de e efe ge hache i jota ka ele eme ene o pe cu erre ese te u uve uvedoble equis ye zeta".split(),
    "abcdefghijklmnopqrstuvwxyz",
))


def spoken_feed_code(query):
    words = query.split()
    if len(words) > 1 and re.fullmatch(r"[a-z]{2,3}", words[0]):
        suffix = spanish_integer(" ".join(words[1:]))
        if suffix is not None:
            return words[0] + str(suffix)
    for index in range(1, min(4, len(words))):
        if not all(word in SPOKEN_LETTERS or (len(word) == 1 and word.isalpha()) for word in words[:index]):
            break
        suffix = spanish_integer(" ".join(words[index:]))
        if suffix is not None:
            return "".join(SPOKEN_LETTERS.get(word, word) for word in words[:index]) + str(suffix)
    return ""


def resolve(value, rows, code_field, label, name_field=None):
    query = normalize(value)
    if query.startswith(label + " "):
        query = query[len(label) + 1:]
    number = spanish_integer(query)
    compact_query = query.replace(" ", "")
    aliases = {compact_query}
    if label == "pienso":
        aliases.add(spoken_feed_code(query))
    if not query:
        raise OrderError(f"Indica el código o nombre de {label}.")

    exact_codes = []
    exact_names = []
    approximate = []
    for row in rows:
        code = scalar(row[code_field])
        code_key = normalize(code)
        name = normalize(row.get(name_field)) if name_field else ""
        if code_key.replace(" ", "") in aliases or (
            number is not None and code_key.isdecimal() and number == int(code_key)
        ):
            exact_codes.append(code)
        if query in (name, f"{code_key} {name}".strip()):
            exact_names.append(code)

        if name and len(query) >= 4 and not query.isdigit():
            query_numbers = set(re.findall(r"\d+", query))
            known_numbers = set(re.findall(r"\d+", f"{code_key} {name}"))
            if query_numbers and not query_numbers <= known_numbers:
                continue
            names = (name, f"{name} {code_key.split()[-1]}")
            score = max(SequenceMatcher(None, query, alias).ratio() for alias in names)
            if set(query.split()) <= set(f"{name} {code_key}".split()):
                score = max(score, 0.9)
            if score >= 0.79:
                approximate.append((score, code))

    candidates = exact_codes or exact_names
    if not candidates and approximate:
        best = max(score for score, _ in approximate)
        candidates = [code for score, code in approximate if best - score <= 0.08]
    candidates = sorted(set(candidates))
    if len(candidates) == 1:
        return candidates[0]
    if candidates:
        raise OrderError(f"Hay varias opciones de {label}: {', '.join(candidates)}. ¿Cuál eliges?")
    raise OrderError(f"No encuentro {label} «{scalar(value)}». Indica el código o nombre exacto.")


def kilos(value, maximum=27000):
    text = re.sub(r"\s*(?:kg|kilos?|kilogramos?)\.?$", "", scalar(value).lower())
    if len(text) > 80:
        raise OrderError("Indica una cantidad válida en kilos para cada silo.")
    if re.fullmatch(r"\d{1,3}(?:[. ]\d{3})+(?:,\d+)?", text) and not text.startswith("0") and type(value) is str:
        text = text.replace(".", "").replace(" ", "")
    if re.fullmatch(r"\d+(?:[.,]\d+)?", text):
        amount = Decimal(text.replace(",", "."))
    else:
        number = spanish_integer(text) if re.fullmatch(r"[a-záéíóúüñ ]+", text) else None
        if number is None:
            raise OrderError("Indica una cantidad válida en kilos para cada silo.")
        amount = Decimal(number)
    if not 0 < float(amount) < float("inf") or (maximum is not None and amount > maximum):
        raise OrderError("Cada línea debe tener una cantidad positiva de hasta 27.000 kg.")
    return amount


def delivery_date(value, now=None):
    now = now or madrid_now()
    today = now.date()
    text = scalar(value)
    if not text:
        delivery = today + timedelta(days=1 if now.hour < 13 else 2)
        if today.weekday() == 4:
            delivery = today + timedelta(days=3 if now.hour < 13 else 4)
        if delivery.weekday() >= 5:
            delivery += timedelta(days=7 - delivery.weekday())
        return delivery.strftime("%Y%m%d")
    name = normalize(text)
    if name in {"hoy", "manana", "pasado manana"}:
        delivery = today + timedelta(days={"hoy": 0, "manana": 1, "pasado manana": 2}[name])
    elif name.startswith("dia ") and spanish_integer(name[4:]) in range(1, 32):
        day = spanish_integer(name[4:])
        for offset in range(12):
            month = today.month - 1 + offset
            try:
                delivery = today.replace(year=today.year + month // 12, month=month % 12 + 1, day=day)
            except ValueError:
                continue
            if delivery >= today:
                break
        else:
            raise OrderError("Indica una fecha de entrega completa.")
    else:
        if text.isdecimal() and len(text) != 8:
            raise OrderError("Indica una fecha de entrega válida, con día, mes y año.")
        for date_format in ("%Y%m%d", "%Y-%m-%d", "%d-%m-%Y", "%d/%m/%Y"):
            try:
                delivery = datetime.strptime(text, date_format).date()
                break
            except ValueError:
                continue
        else:
            raise OrderError("Indica una fecha de entrega válida, con día, mes y año.")
    if delivery.weekday() >= 5:
        delivery += timedelta(days=7 - delivery.weekday() + (now.hour >= 13))
    return delivery.strftime("%Y%m%d")


def active_stage(rows):
    return max((row["Etapa"] for row in rows if row["Real"] > 0), default=1)


def stage_summary(program):
    if program["program_type"] != "ENGORDE" or not program["rows"]:
        return ""
    stage = active_stage(program["rows"])
    row = next((item for item in program["rows"] if item["Etapa"] == stage), None)
    if row is None:
        raise OrderError("El programa no tiene datos de la etapa actual.")
    return f"Etapa {stage}, pienso {row['Pienso']}. Pendiente del previsto: {max(0, row['Prevista'] - row['Real']):g} kg."


def split_order(order):
    lines = [
        (group["Pienso"], line["Silo"], Decimal(line["Kilos"].replace(",", ".")))
        for group in order["Lineas"] for line in group["LineasPienso"]
    ]
    remaining = sum(quantity for _, _, quantity in lines)
    if remaining <= 27000:
        return [order]

    targets = []
    while remaining > 27000:
        size = min(Decimal(27000), remaining - 5000)
        targets.append(size)
        remaining -= size
    targets.append(remaining)

    parts = []
    index = 0
    available = lines[0][2]
    for size in targets:
        groups = {}
        while size:
            feed, silo, _ = lines[index]
            take = min(size, available)
            groups.setdefault(feed, []).append({"Kilos": format(take, "f").replace(".", ","), "Silo": silo})
            size -= take
            available -= take
            if not available:
                index += 1
                if index < len(lines):
                    available = lines[index][2]
        parts.append({
            **order, "Lineas": [{"Pienso": feed, "LineasPienso": allocations} for feed, allocations in groups.items()],
        })
    return parts


def validate_program(program, groups, feeds):
    rows = program["rows"]
    circuit = program["program_type"]
    if circuit == "MADRES":
        allowed = {(row["Pienso"], str(row["Silo"])) for row in rows}
        for group in groups:
            feed = group["Pienso"]
            for line in group["LineasPienso"]:
                if feeds[feed]["Etapa"] is not None or (feed, line["Silo"]) not in allowed:
                    raise OrderError(f"El pienso {feed} no está permitido en el silo {line['Silo']}.")
        return

    if circuit != "ENGORDE" or not rows:
        raise OrderError("La granja no tiene un programa de alimentación válido.")

    by_stage = {row["Etapa"]: row for row in rows}
    current = active_stage(rows)
    last_stage = max(by_stage)
    requested = defaultdict(Decimal)
    secondary = defaultdict(Decimal)
    for group in groups:
        feed = group["Pienso"]
        info = feeds[feed]
        stage = info["Etapa"]
        row = by_stage.get(stage)
        is_secondary = row is not None and row["Pienso"] != feed and info.get("Principal") is False
        if row is None or stage < current or (row["Pienso"] != feed and not is_secondary):
            raise OrderError(f"El pienso {feed} no está disponible en la etapa actual o en las siguientes.")
        if (stage == last_stage or current == last_stage) and info["Medicado"]:
            raise OrderError("En la última etapa no se permite pienso medicado.")
        total = sum(Decimal(scalar(line["Kilos"]).replace(",", ".")) for line in group["LineasPienso"])
        requested[stage] += total
        if is_secondary:
            secondary[stage] += total

    for stage, total in requested.items():
        row = by_stage[stage]
        planned = Decimal(str(row["Prevista"]))
        real = Decimal(str(row["Real"]))
        pending = max(0, planned - real)
        if secondary[stage] > pending:
            raise OrderError(f"En la etapa {stage} solo quedan {pending} kg para piensos secundarios.")
        maximum = planned * (100 + Decimal(str(row["Desvio"]))) / 100
        if real + total > maximum:
            available = max(Decimal(0), maximum - real)
            raise OrderError(f"En la etapa {stage} quedan como máximo {available.normalize():f} kg. Corrige los kilos.")

    if current not in by_stage:
        raise OrderError("Falta la etapa inicial en el programa de alimentación.")
    target_stage = max(requested)
    for stage in range(current, target_stage):
        row = by_stage.get(stage)
        if row is None:
            raise OrderError(f"El programa no tiene datos para validar la etapa {stage}.")
        minimum = Decimal(str(row["Prevista"])) * (100 - Decimal(str(row["DesvioInf"]))) / 100
        remaining = minimum - Decimal(str(row["Real"])) - requested[stage]
        if remaining > 0:
            raise OrderError(f"Faltan {remaining.normalize():f} kg en la etapa {stage} para avanzar a la siguiente.")
