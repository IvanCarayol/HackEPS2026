from collections import defaultdict
from copy import deepcopy
from datetime import datetime
from decimal import Decimal

from agent_input import as_dict, explicit_confirmation, is_exit, negative_confirmation, scalar
from watch_reply import with_memory_event
from .order_rules import OrderError, active_stage, delivery_date, kilos, resolve, split_order, stage_summary, validate_program


class PedidoPiensoAgent:
    AGENT_NAME = "PedidoPienso"
    EXIT_STATES = {"PP_EXIT"}
    INFO_STATES = {
        "PP_INFO_FARMS",
        "PP_INFO_SILOS",
        "PP_INFO_PROGRAM",
        "PP_INFO_FEEDS",
        "PP_INFO_PEDIDO",
    }
    VALID_STATES = {
        "PP_WAITING_REQUEST",
        "PP_CAPTURE",
        "PP_CONFIRM",
        "PP_CREATE",
        "PP_INFO_FARMS",
        "PP_INFO_SILOS",
        "PP_INFO_PROGRAM",
        "PP_INFO_PEDIDO",
        "PP_EXIT",
    }

    def __init__(self, payload, brain_api, logger=None):
        self.payload = payload or {}
        self.brain_api = brain_api
        self.logger = logger

        self.userMessageText = (self.payload.get("user_text") or "").strip()
        self.prevState = self.load_previous_state()
        self.chatGPTResponse = self.prevState
        self.delete_conversation_requested = False
        self.memory_event = None
        self.stage_message = ""

    def run(self):
        raise NotImplementedError("app.py debe orquestar el flujo del agente.")

    def end_conversation(self):
        """Solicita a Brain que elimine el contexto al terminar esta respuesta."""
        self.delete_conversation_requested = True

    def build_default_pedido(self):
        return {
            "Granja": "",
            "FechaPedido": "",
            "LoteGranja": "",
            "Lineas": [],
            "Observaciones": "",
        }

    def build_default_state(self):
        return {
            "ModelName": self.AGENT_NAME,
            "ModelParms": {
                "Pedido": [],
                "Estado": "PP_WAITING_REQUEST",
                "Validado": "No",
            },
            "Message_text": "Hola. Indicame que quieres hacer con el pedido de pienso.",
            "Message_voice": "Hola. Indicame que quieres hacer con el pedido de pienso.",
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
        old_orders = previous.get("Pedido", [])
        self.farm_informed = scalar(previous.get("GranjaInformada"))
        orders = deepcopy(proposed.get("Pedido", old_orders))
        parms = {"Estado": "PP_CAPTURE", "Validado": "No", "Pedido": orders}
        parms["GranjaInformada"] = self.farm_informed
        self.chatGPTResponse = self.build_default_state()
        self.chatGPTResponse["ModelParms"] = parms

        state = scalar(proposed.get("Estado"))
        if is_exit(self.userMessageText, state, "PP_EXIT"):
            parms["Estado"] = "PP_EXIT"
            self.set_message("He cerrado la conversación de pedidos.")
            return
        if previous.get("Estado") == "PP_BATCH_UNCERTAIN":
            parms.update(previous)
            self.set_message("Hay un reparto sin verificar. Revisa los pedidos en Brain y di «salir» cuando termines.")
            return
        if previous.get("Estado") == "PP_CONFIRM" and negative_confirmation(self.userMessageText):
            parms["Pedido"] = old_orders
            self.set_message("¿Qué dato quieres cambiar en el pedido?")
            return
        if state == "PP_INFO_PEDIDO":
            orders = deepcopy(old_orders)
            parms["Pedido"] = orders
        elif state in self.INFO_STATES:
            parms["Pedido"] = old_orders
            self.show_info(state, orders)
            if not old_orders and parms["Estado"] != state:
                self.end_conversation()
            return
        if not isinstance(orders, list) or any(not isinstance(order, dict) for order in orders):
            parms["Pedido"] = old_orders
            self.set_message("No he entendido los datos del pedido. ¿Puedes repetirlos?")
            return
        if not orders:
            parms["Estado"] = "PP_WAITING_REQUEST"
            self.set_message("¿Para qué granja quieres pedir pienso?")
            return

        try:
            if len(orders) != 1:
                raise OrderError("Cada pedido admite una sola granja. ¿Con cuál quieres continuar?")
            order = self.validatePedido(orders[0])
        except OrderError as error:
            self.set_message(f"{self.stage_message} {error}".strip())
            return
        except Exception:
            if self.logger:
                self.logger.warning("Brain no proporcionó los datos necesarios para comprobar el pedido.")
            self.set_message("No he podido consultar los datos de la granja. Inténtalo de nuevo.")
            return

        parms["Pedido"] = [order]
        parts = split_order(order)
        if len(parts) > 1:
            parms["Partes"] = parts
        parms["Validado"] = "Si"
        if (explicit_confirmation(self.userMessageText)
                and previous.get("Estado") == "PP_CONFIRM"
                and previous.get("Validado") == "Si"
                and [order] == old_orders
                and previous.get("Partes", [order]) == parts):
            parms["Estado"] = "PP_CREATE"
            return

        parms["Estado"] = "PP_CONFIRM"
        lines = ", ".join(
            f"{line['Kilos']} kg de {group['Pienso']} al silo {line['Silo']}"
            for group in order["Lineas"] for line in group["LineasPienso"]
        )
        date = datetime.strptime(order["FechaPedido"], "%Y%m%d").strftime("%d/%m/%Y")
        notes = f" Observaciones: {order['Observaciones']}." if order["Observaciones"] else ""
        if len(parts) > 1:
            lines = " | ".join(
                f"Pedido {number}: " + ", ".join(
                    f"{line['kilos']:g} kg de {line['pienso']} al silo {line['silo']}"
                    for line in self.order_lines(part)
                )
                for number, part in enumerate(parts, 1)
            )
        self.set_message(
            (f"{self.stage_message} Granja {order['Granja']}, lote {order['LoteGranja']}, {date}. "
             f"{lines}.{notes} ¿Confirmas el pedido?").lstrip()
        )

    def processResponse(self):
        parms = self.chatGPTResponse["ModelParms"]
        if parms["Estado"] == "PP_EXIT":
            self.end_conversation()
            return
        if parms["Estado"] != "PP_CREATE" or parms["Validado"] != "Si":
            return
        if "Partes" in parms:
            self.create_parts(parms)
            return
        try:
            result = self.createPedido(parms["Pedido"][0])
            order_id = result["pedido"]["pedido_id"]
            if not scalar(order_id):
                raise ValueError("Falta el identificador del pedido")
        except Exception:
            if self.logger:
                self.logger.warning("Brain no confirmó la creación del pedido.")
            parms["Estado"] = "PP_CAPTURE"
            parms["Validado"] = "No"
            self.set_message("No he podido comprobar si se creó el pedido. Compruébalo antes de volver a pedirlo.")
            return
        order = parms["Pedido"][0]
        lines = self.order_lines(order)
        self.memory_event = {
            "kind": "order", "id": str(order_id), "farm": order["Granja"],
            "date": order["FechaPedido"], "lot": order["LoteGranja"],
            "kilos": sum(line["kilos"] for line in lines),
            "kg": self.kilos_by_feed(lines),
            "lines": ", ".join(
                f"{line['pienso']}: {line['kilos']:g} kg / silo {line['silo']}" for line in lines
            ),
        }
        parms["Validado"] = "No"
        self.set_message(f"Pedido {order_id} creado.")
        self.end_conversation()

    def create_parts(self, parms):
        accepted = []
        for index, part in enumerate(parms["Partes"], 1):
            try:
                result = self.createPedido(part)
                order_id = scalar(result["pedido"]["pedido_id"])
                if not order_id:
                    raise ValueError("Falta el identificador del pedido.")
                lines = self.order_lines(part)
                accepted.append([order_id, sum(line["kilos"] for line in lines), self.kilos_by_feed(lines)])
            except Exception:
                parms["PedidosConfirmados"] = accepted
                parms["Estado"] = "PP_BATCH_UNCERTAIN"
                parms["Validado"] = "No"
                ids = ", ".join(item[0] for item in accepted) or "ninguno"
                self.set_message(
                    f"Pedidos confirmados: {ids}. No pude comprobar la parte {index}. "
                    "Revisa los pedidos en Brain antes de repetir."
                )
                break
        else:
            parms["Validado"] = "No"
            self.set_message("Pedidos creados: " + ", ".join(item[0] for item in accepted) + ".")
            self.end_conversation()
        if accepted:
            order = parms["Pedido"][0]
            self.memory_event = {
                "kind": "order_batch", "orders": accepted[-10:], "farm": order["Granja"],
                "date": order["FechaPedido"], "lot": order["LoteGranja"],
            }

    def validatePedido(self, draft):
        if not scalar(draft.get("Granja")):
            raise OrderError("¿Para qué granja quieres pedir pienso?")
        farms = self.brain_api["get_farms"](vigente_only=False)["farms"]
        farm_code = resolve(draft["Granja"], farms, "Granja", "granja", "Nombre")
        farm = self.brain_api["get_farm"](farm_code)["farm"]
        if farm["Vigente"] is not True:
            raise OrderError("Esa granja no está vigente. Indica otra granja.")
        program = self.brain_api["get_farm_program"](farm_code)["program"]
        if farm_code != getattr(self, "farm_informed", ""):
            self.stage_message = stage_summary(program)
            self.farm_informed = farm_code
            self.chatGPTResponse["ModelParms"]["GranjaInformada"] = farm_code

        lots = self.brain_api["get_farm_lots"](farm_code)["lots"]
        active = [lot for lot in lots if lot["Estado"] is True and lot["Granja"] == farm_code]
        if not active:
            raise OrderError("Esa granja no tiene un lote activo. Indica otra granja.")
        lot = scalar(draft.get("LoteGranja"))
        if not lot and len(active) == 1:
            lot = active[0]["Lote"]
        elif not lot:
            choices = ", ".join(row["Lote"] for row in active)
            raise OrderError(f"Hay varios lotes activos: {choices}. ¿Cuál quieres usar?")
        else:
            lot = resolve(lot, active, "Lote", "lote")

        groups = draft.get("Lineas")
        if not isinstance(groups, list) or not groups:
            raise OrderError("¿Qué pienso quieres pedir?")
        silos = self.brain_api["get_farm_silos"](farm_code)["silos"]
        silos = [row for row in silos if row["Granja"] == farm_code]
        capacities = {str(row["Silo"]): row["Capacidad"] for row in silos}
        catalog = self.brain_api["get_piensos"]()["piensos"]
        feeds = {row["Pienso"]: row for row in catalog}
        silo_totals = defaultdict(Decimal)
        normalized_groups = []
        for group in groups:
            group = as_dict(group)
            if not scalar(group.get("Pienso")):
                raise OrderError("¿Qué pienso quieres pedir?")
            feed = resolve(group["Pienso"], catalog, "Pienso", "pienso", "Descripcion")
            allocations = group.get("LineasPienso")
            if not isinstance(allocations, list) or not allocations:
                raise OrderError(f"¿Cuántos kilos de {feed} quieres y en qué silo?")
            normalized_allocations = []
            for allocation in allocations:
                allocation = as_dict(allocation)
                if not scalar(allocation.get("Silo")):
                    raise OrderError(f"¿En qué silo quieres el pienso {feed}?")
                silo = resolve(allocation["Silo"], silos, "Silo", "silo")
                quantity = kilos(allocation.get("Kilos"), maximum=None)
                silo_totals[silo] += quantity
                normalized_allocations.append({
                    "Kilos": format(quantity.normalize(), "f").replace(".", ","), "Silo": silo,
                })
            normalized_groups.append({"Pienso": feed, "LineasPienso": normalized_allocations})

        for silo, total in silo_totals.items():
            if total > capacities[silo]:
                raise OrderError(f"El silo {silo} admite {capacities[silo]} kg. Corrige los kilos o el reparto.")
        total = sum(silo_totals.values())
        if total < 5000:
            raise OrderError("Cada pedido debe sumar entre 5.000 y 27.000 kg. Indica al menos 5.000 kg.")
        if total > 27000 and program["program_type"] == "ENGORDE":
            normalized_groups.sort(key=lambda group: feeds[group["Pienso"]]["Etapa"] or 0)

        order = {
            "Granja": farm_code,
            "FechaPedido": delivery_date(draft.get("FechaPedido")),
            "LoteGranja": lot,
            "Lineas": normalized_groups,
            "Observaciones": scalar(draft.get("Observaciones")),
        }
        validate_program(program, normalized_groups, feeds)
        if total > 27000 and program["program_type"] == "ENGORDE":
            projected = {**program, "rows": [dict(row) for row in program["rows"]]}
            stages = {row["Etapa"]: row for row in projected["rows"]}
            for part in split_order(order):
                validate_program(projected, part["Lineas"], feeds)
                for group in part["Lineas"]:
                    row = stages[feeds[group["Pienso"]]["Etapa"]]
                    quantity = sum(kilos(line["Kilos"], maximum=None) for line in group["LineasPienso"])
                    row["Real"] = Decimal(str(row["Real"])) + quantity
        return order

    def show_info(self, state, orders):
        try:
            if state == "PP_INFO_FARMS":
                farms = self.brain_api["get_farms"]()["farms"]
                items = [f"{farm['Nombre']} ({farm['Granja']})" for farm in farms]
            elif state == "PP_INFO_FEEDS":
                catalog = self.brain_api["get_piensos"]()["piensos"]
                items = [f"{row['Pienso']} · {row['Descripcion']}" for row in catalog]
            else:
                farm = as_dict(orders[0]).get("Granja") if isinstance(orders, list) and orders else ""
                if not scalar(farm):
                    self.set_message("¿De qué granja quieres consultar los datos?")
                    self.chatGPTResponse["ModelParms"]["Estado"] = state
                    return
                farms = self.brain_api["get_farms"]()["farms"]
                code = resolve(farm, farms, "Granja", "granja", "Nombre")
                if state == "PP_INFO_SILOS":
                    silos = self.brain_api["get_farm_silos"](code)["silos"]
                    items = [f"Silo {row['Silo']}: {row['Capacidad']} kg" for row in silos]
                else:
                    program = self.brain_api["get_farm_program"](code)["program"]
                    if program["program_type"] == "ENGORDE" and program["rows"]:
                        stage = active_stage(program["rows"])
                        row = next((item for item in program["rows"] if item["Etapa"] == stage), None)
                        if row is None:
                            raise OrderError("El programa no tiene datos de la etapa actual.")
                        self.set_message(
                            f"Granja {code}: etapa {stage}, pienso {row['Pienso']}. "
                            f"Pendiente del previsto: {max(0, row['Prevista'] - row['Real'])} kg."
                        )
                        return
                    items = [f"Silo {row['Silo']}: {row['Pienso']}" for row in program["rows"]]
            summary = "; ".join(items[:6]) or "No hay datos disponibles."
            suffix = f" Hay {len(items)} resultados en total." if len(items) > 6 else ""
            self.set_message(summary + suffix)
        except OrderError as error:
            self.chatGPTResponse["ModelParms"]["Estado"] = state
            self.set_message(str(error))
        except (KeyError, ValueError, OSError):
            self.set_message("No he podido consultar esos datos. Inténtalo de nuevo.")

    @staticmethod
    def kilos_by_feed(lines):
        totals = defaultdict(float)
        for line in lines:
            totals[line["pienso"]] += line["kilos"]
        return {code: round(quantity, 6) for code, quantity in totals.items()}

    @staticmethod
    def order_lines(order):
        return [
            {"pienso": group["Pienso"], "kilos": float(line["Kilos"].replace(",", ".")), "silo": line["Silo"]}
            for group in order["Lineas"] for line in group["LineasPienso"]
        ]

    def createPedido(self, pedido):
        return self.brain_api["create_pedido"](
            granja=pedido["Granja"],
            fecha_pedido=pedido["FechaPedido"],
            lote_granja=pedido["LoteGranja"],
            lines=self.order_lines(pedido),
            observaciones=pedido["Observaciones"],
        )

    def set_message(self, message_text, message_voice=None):
        self.chatGPTResponse["Message_text"] = message_text
        self.chatGPTResponse["Message_voice"] = message_voice or message_text

    def build_result(self):
        reply_text = (self.chatGPTResponse.get("Message_text") or "").strip()
        reply_voice = (self.chatGPTResponse.get("Message_voice") or reply_text).strip()
        return {
            "reply": with_memory_event(
                reply_text or "No tengo una respuesta valida ahora mismo.", self.memory_event
            ),
            "voice_reply": reply_voice or reply_text,
            "delete_conversation": self.delete_conversation_requested,
            "agent_state": self.chatGPTResponse,
        }
