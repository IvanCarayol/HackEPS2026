import re
import unicodedata
from datetime import datetime, timezone
try:
    from zoneinfo import ZoneInfo
except ImportError:  # Python 3.8
    from backports.zoneinfo import ZoneInfo


MADRID = ZoneInfo("Europe/Madrid")


def madrid_now():
    return datetime.now(MADRID)


def as_dict(value):
    return value if isinstance(value, dict) else {}


def scalar(value):
    return str(value).strip() if type(value) in (str, int, float) else ""


def normalize(value):
    value = unicodedata.normalize("NFKD", scalar(value).lower())
    value = "".join(char for char in value if not unicodedata.combining(char))
    return " ".join(re.findall(r"[a-z0-9]+", value))


def explicit_confirmation(text):
    return normalize(text) in {
        "si", "confirmo", "si confirmo", "confirmar", "de acuerdo", "adelante",
        "confirmo el pedido", "confirmo el recordatorio", "confirmo la alarma",
        "si crea el pedido", "si crea el recordatorio", "si crea la alarma",
        "si adelante", "si confirmo el pedido", "si confirmo el recordatorio",
        "vale", "correcto", "todo correcto", "si hazlo", "de acuerdo hazlo",
        "si registralo", "si confirmo la alarma",
    }


def negative_confirmation(text):
    return normalize(text) in {"no", "no confirmo", "aun no", "todavia no", "no es correcto"}


def requested_agent(text):
    words = normalize(text)
    if re.match(r"^(?:por favor )?(?:avisame|recuerdame|pon(?:me)?(?: un| una)? (?:alarma|recordatorio)|(?:alarma|recordatorio) (?:para|en))\b", words):
        return "Recordatorios"
    if re.match(r"^(?:por favor )?(?:quiero pedir|quiero hacer un pedido|pide|pideme|haz un pedido)\b", words) and "pienso" in words.split():
        return "PedidoPienso"
    return None


def is_exit(text, proposed_state, exit_state):
    return proposed_state == exit_state or normalize(text) in {
        "salir", "terminar", "cancelar", "cancela", "quiero salir",
    }


def valid_madrid_instant(local_time):
    instants = set()
    for fold in (0, 1):
        instant = local_time.replace(tzinfo=MADRID, fold=fold).astimezone(timezone.utc)
        if instant.astimezone(MADRID).replace(tzinfo=None) == local_time:
            instants.add(instant)
    if len(instants) != 1:
        raise ValueError("Esa hora es ambigua o no existe por el cambio de hora. Indica otra hora.")
    return instants.pop()
