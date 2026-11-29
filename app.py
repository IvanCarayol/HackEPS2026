"""
Required packages:
    pip install -r requirements.txt

Run locally:
    python app.py
"""

import logging
import sqlite3
from agent_input import as_dict, explicit_confirmation, madrid_now, requested_agent
from urllib.parse import urljoin

import requests
from flask import Flask, jsonify, request

from PedidoPienso.PedidoPiensoAgent import PedidoPiensoAgent
from PedidoPienso.PedidoPiensoPrompt import PedidoPiensoPrompt
from Recordatorios.ReminderAgent import ReminderAgent
from Recordatorios.ReminderPrompt import ReminderPrompt
from call_LLM import call_llm_json
from web_orders import save_order
from config import (
    AUTO_REGISTER_ON_STARTUP,
    BRAIN_BASE_URL,
    BRAIN_TOKEN,
    DEVICE_ID,
    HTTP_TIMEOUT_SECONDS,
    LOCAL_PORT,
    PUBLIC_ENDPOINT_URL,
)


app = Flask(__name__)
logging.basicConfig(
    level=logging.INFO,
    format="%(asctime)s | %(levelname)s | %(message)s",
)
logger = logging.getLogger("participant_agent")


def build_brain_headers():
    return {
        "X-Brain-Participant-Token": BRAIN_TOKEN,
        "X-Brain-Register-Token": BRAIN_TOKEN,
        "X-Device-Id": DEVICE_ID,
        "Content-Type": "application/json",
    }


def brain_get(path, params=None):
    url = urljoin(BRAIN_BASE_URL.rstrip("/") + "/", path.lstrip("/"))
    response = requests.get(
        url,
        params=params or {},
        headers=build_brain_headers(),
        timeout=HTTP_TIMEOUT_SECONDS,
    )
    response.raise_for_status()
    return response.json()


def brain_post(path, payload):
    url = urljoin(BRAIN_BASE_URL.rstrip("/") + "/", path.lstrip("/"))
    response = requests.post(
        url,
        json=payload,
        headers=build_brain_headers(),
        timeout=HTTP_TIMEOUT_SECONDS,
    )
    response.raise_for_status()
    return response.json()


def register_agent():
    payload = {
        "device_id": DEVICE_ID,
        "endpoint_url": PUBLIC_ENDPOINT_URL,
        "metadata": {
            "local_port": LOCAL_PORT,
        },
    }
    result = brain_post("/register_endpoint", payload)
    logger.info("URL publica registrada en brain | result=%s", result)
    return result


def get_farms(vigente_only=True):
    return brain_get(
        "/participant_api/farms",
        {
            "device_id": DEVICE_ID,
            "vigente_only": 1 if vigente_only else 0,
        },
    )


def get_farm(granja):
    return brain_get(f"/participant_api/farms/{granja}", {"device_id": DEVICE_ID})


def get_farm_lots(granja):
    return brain_get(f"/participant_api/farms/{granja}/lotes", {"device_id": DEVICE_ID})


def get_farm_silos(granja):
    return brain_get(f"/participant_api/farms/{granja}/silos", {"device_id": DEVICE_ID})


def get_farm_program(granja):
    return brain_get(f"/participant_api/farms/{granja}/programa", {"device_id": DEVICE_ID})


def get_piensos():
    return brain_get("/participant_api/piensos", {"device_id": DEVICE_ID})


def create_pedido(granja, fecha_pedido, lote_granja, lines, metadata=None, observaciones=""):
    payload = {
        "device_id": DEVICE_ID,
        "granja": granja,
        "fecha_pedido": fecha_pedido,
        "lote_granja": lote_granja,
        "lines": lines,
        "observaciones": observaciones or "",
        "metadata": metadata or {},
    }
    result = brain_post("/participant_api/pedidos", payload)
    try:
        save_order(DEVICE_ID, result)
    except (OSError, sqlite3.Error):
        logger.exception("No se pudo guardar la copia del pedido para el panel web")
    return result


def list_reminders(include_closed=False, limit=10):
    return brain_get(
        "/participant_api/reminders",
        {
            "device_id": DEVICE_ID,
            "include_closed": 1 if include_closed else 0,
            "limit": limit,
        },
    )


def create_reminder(text, scheduled_at, tone="tono1", metadata=None):
    payload = {
        "device_id": DEVICE_ID,
        "text": text,
        "scheduled_at": scheduled_at,
        "tone": tone,
        "metadata": metadata or {},
    }
    return brain_post("/participant_api/reminders", payload)


def cancel_reminder(reminder_id):
    payload = {
        "device_id": DEVICE_ID,
        "reminder_id": reminder_id,
    }
    return brain_post("/participant_api/reminders/cancel", payload)


def build_pedido_pienso_brain_api():
    return {
        "get_farms": get_farms,
        "get_farm": get_farm,
        "get_farm_lots": get_farm_lots,
        "get_farm_silos": get_farm_silos,
        "get_farm_program": get_farm_program,
        "get_piensos": get_piensos,
        "create_pedido": create_pedido,
    }


def build_recordatorios_brain_api():
    return {
        "list_reminders": list_reminders,
        "create_reminder": create_reminder,
        "cancel_reminder": cancel_reminder,
    }


def run_llm_agent(agent, prompt_text):
    if not agent.userMessageText:
        return {
            "reply": "No he recibido texto del usuario.",
            "voice_reply": "No he recibido texto del usuario.",
            "delete_conversation": False,
            "agent_state": agent.prevState,
        }

    previous = as_dict(agent.prevState.get("ModelParms"))
    if (
        (previous.get("Estado") == "REM_CONFIRM_CANCEL"
         or (previous.get("Estado") in ("PP_CONFIRM", "REM_CONFIRM") and previous.get("Validado") == "Si"))
        and explicit_confirmation(agent.userMessageText)
    ):
        # Una confirmación breve se refiere al resumen mostrado en el turno anterior.
        llm_response = agent.prevState
    else:
        current_datetime_text = madrid_now().strftime("%Y-%m-%d %H:%M:%S")
        llm_response = call_llm_json(
            brain_base_url=BRAIN_BASE_URL,
            brain_token=BRAIN_TOKEN,
            device_id=DEVICE_ID,
            prompt_text=f"Fecha y hora actual: {current_datetime_text}\n\n{prompt_text}",
            previous_state=agent.prevState,
            user_text=agent.userMessageText,
            timeout_seconds=HTTP_TIMEOUT_SECONDS,
            logger=logger,
        )
    agent.set_llm_response(llm_response)
    agent.validateResponse()
    agent.processResponse()
    return agent.build_result()


def handle_pedido_pienso(payload):
    agent = PedidoPiensoAgent(
        payload=payload,
        brain_api=build_pedido_pienso_brain_api(),
        logger=logger,
    )
    return run_llm_agent(agent, PedidoPiensoPrompt)


def handle_recordatorios(payload):
    agent = ReminderAgent(
        payload=payload,
        brain_api=build_recordatorios_brain_api(),
        logger=logger,
    )
    return run_llm_agent(agent, ReminderPrompt)


def handle_generic_agent(selected_agent):
    reply = (
        f"El agente {selected_agent or 'desconocido'} no esta implementado en este backend del grupo."
    )
    return {
        "reply": reply,
        "voice_reply": reply,
        "delete_conversation": True,
        "agent_state": {
            "ModelName": selected_agent or "UnknownAgent",
            "ModelParms": {},
            "Message_text": reply,
            "Message_voice": reply,
        },
    }


def handle_agent_request(payload):
    user_text = (payload.get("user_text") or "").strip()
    selected_agent = (payload.get("selected_agent") or "").strip()
    if not user_text:
        return {"reply": "No he recibido texto del usuario."}
    if not selected_agent:
        return {"reply": "No he recibido selected_agent desde brain."}

    target = requested_agent(user_text)
    if (selected_agent in {"PedidoPienso", "Recordatorios"} and target
            and target != selected_agent):
        current = "pedidos de pienso" if selected_agent == "PedidoPienso" else "recordatorios"
        message = f"Sigues en {current}. Di «salir» y luego repite la petición."
        return {
            "reply": message,
            "voice_reply": message,
            "delete_conversation": False,
            "agent_state": payload.get("previous_state") or {},
        }

    if selected_agent == "PedidoPienso":
        return handle_pedido_pienso(payload)
    if selected_agent == "Recordatorios":
        return handle_recordatorios(payload)

    return handle_generic_agent(selected_agent)


@app.route("/health", methods=["GET"])
def health():
    return jsonify(
        {
            "ok": True,
            "device_id": DEVICE_ID,
            "public_endpoint_url": PUBLIC_ENDPOINT_URL,
            "implemented_agents": ["PedidoPienso", "Recordatorios"],
        }
    ), 200


@app.route("/register", methods=["POST"])
def register():
    try:
        result = register_agent()
        return jsonify(result), 200
    except Exception as error:
        logger.exception("No se pudo registrar el agente")
        return jsonify({"error": str(error)}), 500


@app.route("/agent", methods=["POST"])
def agent():
    try:
        payload = request.get_json(silent=True) or {}
        logger.info("Peticion recibida en /agent | payload=%s", payload)
        result = handle_agent_request(payload)

        reply = (result.get("reply") or "").strip()
        if not reply:
            return jsonify({"reply": "El agente no devolvio respuesta valida."}), 200

        return jsonify(result), 200
    except Exception as error:
        logger.exception("Error interno del agente del participante")
        return jsonify({"reply": f"Error interno del agente: {error}"}), 500


if __name__ == "__main__":
    logger.info(
        "Iniciando agente participante | device_id=%s | port=%s | endpoint=%s",
        DEVICE_ID,
        LOCAL_PORT,
        PUBLIC_ENDPOINT_URL,
    )

    if AUTO_REGISTER_ON_STARTUP:
        try:
            register_agent()
        except Exception:
            logger.exception("Fallo el auto-registro al arrancar")

    app.run(host="0.0.0.0", port=LOCAL_PORT, debug=False, use_reloader=False)
