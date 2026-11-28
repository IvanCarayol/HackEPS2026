from agent_input import normalize


UNITS = {word: n for n, word in enumerate(
    "cero uno dos tres cuatro cinco seis siete ocho nueve diez once doce trece catorce "
    "quince dieciseis diecisiete dieciocho diecinueve veinte veintiuno veintidos "
    "veintitres veinticuatro veinticinco veintiseis veintisiete veintiocho veintinueve".split()
)}
UNITS.update({"un": 1, "una": 1, "veintiun": 21, "veintiuna": 21})
TENS = dict(zip("treinta cuarenta cincuenta sesenta setenta ochenta noventa".split(), range(30, 100, 10)))
HUNDREDS = dict(zip(
    "cien doscientos trescientos cuatrocientos quinientos seiscientos setecientos ochocientos novecientos".split(),
    range(100, 1000, 100),
))
HUNDREDS["ciento"] = 100


def _under_thousand(words):
    if not words:
        return None
    if words[0] in HUNDREDS:
        remainder = _under_thousand(words[1:]) if len(words) > 1 else 0
        if remainder is None or remainder >= 100:
            return None
        return HUNDREDS[words[0]] + remainder
    if len(words) == 1:
        return UNITS.get(words[0], TENS.get(words[0]))
    if len(words) == 3 and words[0] in TENS and words[1] == "y":
        units = UNITS.get(words[2], 0)
        if 0 < units < 10:
            return TENS[words[0]] + units
    return None


def spanish_integer(value):
    text = normalize(value)
    if text.isdecimal() and len(text) <= 8:
        return int(text)
    words = text.split()
    if words.count("mil") != 1:
        return _under_thousand(words)
    middle = words.index("mil")
    thousands = _under_thousand(words[:middle]) if middle else 1
    remainder = _under_thousand(words[middle + 1:]) if middle < len(words) - 1 else 0
    return thousands * 1000 + remainder if thousands and remainder is not None else None
