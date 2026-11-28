import re
from datetime import datetime

from agent_input import (
    MADRID, as_dict, explicit_confirmation, is_exit, madrid_now, negative_confirmation, normalize, requested_agent,
    scalar, valid_madrid_instant,
)
from spanish_input import spanish_integer
from watch_reply import with_memory_event
from .natural_schedule import natural_schedule, separate_tone


class ReminderAgent:
    AGENT_NAME = "Recordatorios"
    EXIT_STATES = {"REM_EXIT"}
    INFO_STATES = {"REM_INFO_LIST"}
    VALID_STATES = {
        "REM_WAITING_REQUEST",
        "REM_CAPTURE",
        "REM_CONFIRM",
        "REM_CREATE",
        "REM_INFO_LIST",
        "REM_CANCEL",
        "REM_EXIT",
    }
    VALID_TONES = {"tono1", "tono2", "tono3"}

    def __init__(self, payload, brain_api, logger=None):
        self.payload = payload or {}
        self.brain_api = brain_api
        self.logger = logger

        self.userMessageText = (self.payload.get("user_text") or "").strip()
        self.prevState = self.load_previous_state()
        self.chatGPTResponse = self.prevState
        self.delete_conversation_requested = False
        self.memory_event = None

    def end_conversation(self):
        """Solicita a Brain que elimine el contexto al terminar esta respuesta."""
        self.delete_conversation_requested = True

    def build_default_reminder(self):
        return {
            "ReminderId": "",
            "Texto": "",
            "Fecha": "",
            "Hora": "",
            "Tono": "tono1",
        }

    def build_default_state(self):
        return {
            "ModelName": self.AGENT_NAME,
            "ModelParms": {
                "Estado": "REM_WAITING_REQUEST",
                "Validado": "No",
                "Reminder": self.build_default_reminder(),
            },
            "Message_text": "Hola. Dime que recordatorio quieres crear o consultar.",
            "Message_voice": "Hola. Dime que recordatorio quieres crear o consultar.",
        }

    def load_previous_state(self):
        previous_state = self.payload.get("previous_state")
        if not isinstance(previous_state, dict):
            return self.build_default_state()

        if str(previous_state.get("ModelName") or "").strip() != self.AGENT_NAME:
            return self.build_default_state()

        return previous_state

    def set_llm_response(self, llm_response):
        self.chatGPTResponse = llm_response

    def validateResponse(self):
        proposed = as_dict(as_dict(self.chatGPTResponse).get("ModelParms"))
        previous = as_dict(self.prevState.get("ModelParms"))
        previous_reminder = as_dict(previous.get("Reminder"))
        reminder = self.build_default_reminder()
        supplied = as_dict(proposed.get("Reminder"))
        for field in ("Texto", "Fecha", "Hora", "Tono"):
            reminder[field] = scalar(supplied.get(field, previous_reminder.get(field, reminder[field])))
        parms = {"Estado": "REM_CAPTURE", "Validado": "No", "Reminder": reminder}
        self.chatGPTResponse = self.build_default_state()
        self.chatGPTResponse["ModelParms"] = parms

        state = scalar(proposed.get("Estado"))
        pending_cancel = as_dict(previous.get("Cancelacion"))
        if previous.get("Estado") == "REM_CONFIRM_CANCEL" and explicit_confirmation(self.userMessageText):
            parms.update(Estado="REM_CANCEL_CREATE", Cancelacion=pending_cancel)
            return
        cancel_request = re.match(
            r"^(?:quiero )?(?:cancelar|cancela|borra|elimina) (?:(?:el|la|un|una) )?(?:aviso|alarma|recordatorio)\b",
            normalize(self.userMessageText),
        )
        if not cancel_request and is_exit(self.userMessageText, state, "REM_EXIT"):
            parms["Estado"] = "REM_EXIT"
            self.set_message("He cerrado la conversación de recordatorios.")
            return
        if state in self.INFO_STATES:
            parms["Reminder"] = previous_reminder or self.build_default_reminder()
            self.list_reminders()
            return
        if cancel_request or state == "REM_CANCEL" or previous.get("Estado") in {"REM_CANCEL", "REM_CONFIRM_CANCEL"}:
            parms["Reminder"] = previous_reminder or self.build_default_reminder()
            parms["Estado"] = "REM_CANCEL"
            if negative_confirmation(self.userMessageText):
                self.set_message("Conservo el aviso. Indica otro recordatorio o di «salir».")
            else:
                self.prepare_cancellation(parms)
            return
        if previous.get("Estado") == "REM_CONFIRM" and negative_confirmation(self.userMessageText):
            parms["Reminder"] = previous_reminder
            self.set_message("¿Qué quieres cambiar en el recordatorio?")
            return
        phrase, tone = separate_tone(self.userMessageText)
        spoken = natural_schedule(phrase, madrid_now())
        text_clause = re.search(r"\bque\s+(.+)", phrase, flags=re.IGNORECASE)
        text_update = re.search(r"\b(?:texto|mensaje)\b", normalize(phrase))
        new_request = requested_agent(phrase) == self.AGENT_NAME
        if previous_reminder.get("Fecha") and not any((
            spoken, text_clause, text_update, tone, new_request, explicit_confirmation(phrase),
            spanish_integer(phrase) in range(24),
        )):
            reminder.update(previous_reminder)
        if tone and not normalize(phrase):
            reminder.update(previous_reminder)
        if text_clause and spoken:
            reminder["Texto"] = text_clause[1].strip().rstrip(".")
        elif previous_reminder.get("Fecha") and not (text_update or new_request):
            reminder["Texto"] = scalar(previous_reminder.get("Texto"))
        if tone:
            reminder["Tono"] = tone
        if "Fecha" in spoken and "Hora" not in spoken:
            reminder["Hora"] = scalar(previous_reminder.get("Hora"))
        reminder.update(spoken)
        if state == "REM_WAITING_REQUEST" and not any(reminder[k] for k in ("Fecha", "Hora", "Texto")):
            parms["Estado"] = state
            self.set_message("¿Para qué fecha y hora quieres el recordatorio?")
            return

        try:
            self.validateReminder(reminder)
        except ValueError as error:
            self.set_message(str(error))
            return

        parms["Validado"] = "Si"
        if (explicit_confirmation(self.userMessageText)
                and previous.get("Estado") == "REM_CONFIRM"
                and previous.get("Validado") == "Si"
                and reminder == previous_reminder):
            parms["Estado"] = "REM_CREATE"
            return

        parms["Estado"] = "REM_CONFIRM"
        description = reminder["Texto"] or "Alarma sin texto"
        date = datetime.fromisoformat(reminder["Fecha"]).strftime("%d/%m/%Y")
        self.set_message(
            f"{description}. {date} a las {reminder['Hora']}, {reminder['Tono']}. ¿Confirmas?"
        )

    def processResponse(self):
        parms = self.chatGPTResponse["ModelParms"]
        if parms["Estado"] == "REM_EXIT":
            self.end_conversation()
            return
        if parms["Estado"] == "REM_CANCEL_CREATE":
            self.cancel_existing(parms)
            return
        if parms["Estado"] != "REM_CREATE" or parms["Validado"] != "Si":
            return
        try:
            result = self.createReminder(parms["Reminder"])
            reminder_id = result["reminder"]["reminder_id"]
            if not scalar(reminder_id):
                raise ValueError("Falta el identificador del recordatorio")
        except Exception:
            if self.logger:
                self.logger.warning("Brain no confirmó la creación del recordatorio.")
            parms["Estado"] = "REM_CAPTURE"
            parms["Validado"] = "No"
            self.set_message("No he podido comprobar si se creó. Revisa el reloj antes de volver a pedirlo.")
            return
        parms["Reminder"]["ReminderId"] = reminder_id
        reminder = parms["Reminder"]
        self.memory_event = {
            "kind": "reminder", "id": str(reminder_id),
            "text": reminder["Texto"], "tone": reminder["Tono"],
            "scheduled_at": f"{reminder['Fecha']} {reminder['Hora']}",
        }
        parms["Validado"] = "No"
        self.set_message("Recordatorio creado.")
        self.end_conversation()

    def list_reminders(self):
        try:
            items = self.brain_api["list_reminders"](include_closed=False, limit=5)["reminders"]
            summaries = []
            for item in items:
                scheduled = datetime.fromisoformat(item["scheduled_at"].replace("Z", "+00:00"))
                if scheduled.tzinfo is not None:
                    scheduled = scheduled.astimezone(MADRID)
                text = scalar(item.get("text")) or "Alarma sin texto"
                summaries.append(f"Aviso {item['reminder_id']}, {scheduled:%d/%m %H:%M}: {text[:70]}")
            self.set_message(" · ".join(summaries) if summaries else "No hay recordatorios pendientes.")
        except (KeyError, ValueError, OSError):
            self.set_message("No he podido consultar los recordatorios. Inténtalo de nuevo.")

    def prepare_cancellation(self, parms):
        parms["Estado"] = "REM_CANCEL"
        query = normalize(self.userMessageText)
        query = re.sub(r"^(?:quiero )?(?:cancelar|cancela|borra|elimina)\s*", "", query)
        query = re.sub(r"^(?:(?:el|la|un|una) )?(?:aviso|alarma|recordatorio)(?: numero| de)?\b\s*", "", query)
        number = spanish_integer(query)
        try:
            items = self.brain_api["list_reminders"](include_closed=False, limit=50)["reminders"]
            matches = [
                row for row in items
                if (str(row["reminder_id"]) == str(number) if number is not None
                    else bool(query) and query in normalize(row.get("text")))
            ]
        except (KeyError, ValueError, OSError):
            self.set_message("No pude consultar los avisos activos. Inténtalo de nuevo.")
            return
        if len(matches) != 1:
            candidates = matches or items
            options = ", ".join(str(row["reminder_id"]) for row in candidates[:5])
            self.set_message(f"Indica el número del aviso. Avisos disponibles: {options}."
                             if options else "No hay avisos activos para cancelar.")
            return
        row = matches[0]
        reminder_id = str(row["reminder_id"])
        title = scalar(row.get("text")) or "Alarma sin texto"
        when = scalar(row.get("scheduled_at"))[:16].replace("T", " ")
        parms.update(Estado="REM_CONFIRM_CANCEL", Cancelacion={"id": reminder_id})
        self.set_message(f"¿Confirmas cancelar el aviso {reminder_id}, {title}, del {when}?")

    def cancel_existing(self, parms):
        reminder_id = scalar(as_dict(parms.get("Cancelacion")).get("id"))
        parms["Estado"] = "REM_CAPTURE"
        parms.pop("Cancelacion", None)
        if not reminder_id:
            self.set_message("Indica qué aviso quieres cancelar.")
            return
        try:
            result = self.brain_api["cancel_reminder"](reminder_id)
            if result.get("updated") is not True:
                self.set_message("Brain no confirmó la cancelación. Consulta los avisos activos.")
                return
        except (KeyError, ValueError, OSError):
            self.set_message("No pude comprobar la cancelación. Consulta los avisos activos.")
            return
        self.memory_event = {"kind": "reminder_cancel", "id": reminder_id}
        self.set_message(f"Aviso {reminder_id} cancelado.")
        self.end_conversation()

    def validateReminder(self, reminder):
        if not reminder["Fecha"]:
            raise ValueError("¿En qué fecha quieres el recordatorio?")
        for date_format in ("%Y-%m-%d", "%d-%m-%Y", "%d/%m/%Y"):
            try:
                date = datetime.strptime(reminder["Fecha"], date_format).date()
                break
            except ValueError:
                continue
        else:
            raise ValueError("Indica una fecha válida, con día, mes y año.")

        if not reminder["Hora"]:
            raise ValueError("¿A qué hora quieres el recordatorio?")
        for time_format in ("%H:%M", "%H:%M:%S"):
            try:
                time = datetime.strptime(reminder["Hora"], time_format).time()
                break
            except ValueError:
                continue
        else:
            raise ValueError("Indica una hora válida, por ejemplo, las 15:30.")

        instant = valid_madrid_instant(datetime.combine(date, time))
        if instant <= madrid_now():
            raise ValueError("El recordatorio debe quedar en el futuro. Indica otra fecha u hora.")
        reminder["Fecha"] = date.isoformat()
        reminder["Hora"] = time.isoformat(timespec="seconds" if time.second else "minutes")
        tone = reminder["Tono"].lower()
        reminder["Tono"] = tone if tone in self.VALID_TONES else "tono1"

    def createReminder(self, reminder):
        return self.brain_api["create_reminder"](
            text=reminder["Texto"],
            scheduled_at=f"{reminder['Fecha']} {reminder['Hora']}",
            tone=reminder["Tono"],
        )

    def set_message(self, text, voice_text=None):
        message_text = (text or "").strip() or "Indicame que necesitas."
        message_voice = (voice_text or message_text).strip() or message_text
        self.chatGPTResponse["Message_text"] = message_text
        self.chatGPTResponse["Message_voice"] = message_voice

    def build_result(self):
        reply = (self.chatGPTResponse.get("Message_text") or "").strip()
        voice_reply = (self.chatGPTResponse.get("Message_voice") or reply).strip() or reply
        return {
            "reply": with_memory_event(reply, self.memory_event),
            "voice_reply": voice_reply,
            "delete_conversation": self.delete_conversation_requested,
            "agent_state": self.chatGPTResponse,
        }
