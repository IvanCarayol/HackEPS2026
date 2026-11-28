import re
from collections import defaultdict
from datetime import datetime
from decimal import Decimal
from difflib import SequenceMatcher

from agent_input import madrid_now, normalize, scalar


class OrderError(ValueError):
    pass


NUMBERS = {
    "cero": "0", "uno": "1", "dos": "2", "tres": "3", "cuatro": "4",
    "cinco": "5", "seis": "6", "siete": "7", "ocho": "8", "nueve": "9",
    "diez": "10", "once": "11", "doce": "12",
}


def resolve(value, rows, code_field, label, name_field=None):
    query = normalize(value)
    if query.startswith(label + " "):
        query = query[len(label) + 1:]
    if not name_field or query in NUMBERS:
        query = NUMBERS.get(query, query)
    if not query:
        raise OrderError(f"Indica el código o nombre de {label}.")

    exact_codes = []
    exact_names = []
    approximate = []
    for row in rows:
        code = scalar(row[code_field])
        code_key = normalize(code)
        name = normalize(row.get(name_field)) if name_field else ""
        if query == code_key or (
            query.isdigit() and code_key.isdigit()
            and query.lstrip("0") == code_key.lstrip("0")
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


def kilos(value):
    text = scalar(value)
    if not re.fullmatch(r"\d+(?:[.,]\d+)?", text):
        raise OrderError("Indica una cantidad válida en kilos para cada silo.")
    amount = Decimal(text.replace(",", "."))
    if not 0 < float(amount) <= 27000 or amount > 27000:
        raise OrderError("Cada línea debe tener una cantidad positiva de hasta 27.000 kg.")
    return amount


def delivery_date(value):
    text = scalar(value)
    if not text:
        return madrid_now().strftime("%Y%m%d")
    for format_string in ("%Y%m%d", "%Y-%m-%d", "%d-%m-%Y", "%d/%m/%Y"):
        try:
            parsed = datetime.strptime(text, format_string)
        except ValueError:
            continue
        if parsed.strftime(format_string) == text:
            return parsed.strftime("%Y%m%d")
    raise OrderError("Indica una fecha de entrega válida, con día, mes y año.")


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
    current = max((stage for stage, row in by_stage.items() if row["Real"] > 0), default=1)
    last_stage = max(by_stage)
    requested = defaultdict(Decimal)
    for group in groups:
        feed = group["Pienso"]
        info = feeds[feed]
        stage = info["Etapa"]
        row = by_stage.get(stage)
        if row is None or stage < current or row["Pienso"] != feed:
            raise OrderError(f"El pienso {feed} no está disponible en la etapa actual o en las siguientes.")
        if (stage == last_stage or current == last_stage) and info["Medicado"]:
            raise OrderError("En la última etapa no se permite pienso medicado.")
        requested[stage] += sum(Decimal(line["Kilos"]) for line in group["LineasPienso"])

    for stage, total in requested.items():
        row = by_stage[stage]
        maximum = Decimal(row["Prevista"]) * (100 + row["Desvio"]) / 100
        if row["Real"] + total > maximum:
            available = max(0, maximum - row["Real"])
            raise OrderError(f"En la etapa {stage} quedan como máximo {available:g} kg. Corrige los kilos.")

    if current not in by_stage:
        raise OrderError("Falta la etapa inicial en el programa de alimentación.")
    target_stage = max(requested)
    for stage in sorted(by_stage):
        if current <= stage < target_stage:
            row = by_stage[stage]
            minimum = Decimal(row["Prevista"]) * (100 - row["DesvioInf"]) / 100
            remaining = minimum - row["Real"] - requested[stage]
            if remaining > 0:
                raise OrderError(f"Faltan {remaining:g} kg en la etapa {stage} para avanzar a la siguiente.")
