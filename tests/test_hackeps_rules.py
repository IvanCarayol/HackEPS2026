import unittest
import json
from copy import deepcopy
from datetime import datetime
from decimal import Decimal
from importlib import import_module
from unittest.mock import Mock, patch

from agent_input import MADRID, requested_agent
from PedidoPienso.PedidoPiensoAgent import PedidoPiensoAgent
from PedidoPienso.order_rules import OrderError, active_stage, delivery_date, kilos, resolve, validate_program
from Recordatorios.ReminderAgent import ReminderAgent
from Recordatorios.natural_schedule import natural_schedule

ORDER_NOW = datetime(2026, 11, 27, 12, 30, tzinfo=MADRID)


def run_agent(agent_class, api, utterance, proposed=None, previous=None):
    agent = agent_class({"user_text": utterance, "previous_state": previous}, api)
    agent.set_llm_response({"ModelParms": proposed} if proposed is not None else agent.prevState)
    agent.validateResponse()
    agent.processResponse()
    return agent.build_result()


class FeedRulesTest(unittest.TestCase):
    def test_amounts_codes_and_dates(self):
        self.assertEqual(kilos("cinco mil kilos"), 5000)
        self.assertEqual(kilos("10.000"), 10000)
        self.assertEqual(kilos("1,234"), Decimal("1.234"))
        for invalid in ("-5000", "- 5000", "cero", "27000,01", "5 00", "1e4"):
            with self.subTest(invalid=invalid), self.assertRaises(OrderError):
                kilos(invalid)
        catalog = [{"Pienso": "CM-20", "Descripcion": "Reposición madres"}]
        for spoken in ("CM20", "ce eme veinte", "cm veinte", "reposición madres"):
            self.assertEqual(resolve(spoken, catalog, "Pienso", "pienso", "Descripcion"), "CM-20")
        rows = [{"Granja": "0009", "Nombre": "La Era"}, {"Granja": "0010", "Nombre": "La Era"}]
        self.assertEqual(resolve("granja nueve", rows, "Granja", "granja", "Nombre"), "0009")
        with self.assertRaisesRegex(OrderError, "varias"):
            resolve("La Era", rows, "Granja", "granja", "Nombre")
        self.assertEqual(delivery_date("", ORDER_NOW), "20261130")
        self.assertEqual(delivery_date("", ORDER_NOW.replace(hour=13)), "20261201")
        self.assertEqual(delivery_date("28/11/2026", ORDER_NOW.replace(hour=13)), "20261201")
        self.assertEqual(delivery_date("día 25", ORDER_NOW), "20261225")
        with self.assertRaises(OrderError):
            delivery_date("31/02/2027", ORDER_NOW)

    def test_growth_limits_and_secondary_feeds(self):
        rows = [
            {"Etapa": 3, "Pienso": "C-3", "Real": 12700, "Prevista": 25000, "DesvioInf": 25, "Desvio": 40},
            {"Etapa": 4, "Pienso": "C-4", "Real": 0, "Prevista": 25000, "DesvioInf": 25, "Desvio": 40},
        ]
        program = {"program_type": "ENGORDE", "rows": rows}
        feeds = {
            "C-3": {"Etapa": 3, "Medicado": False},
            "C-4": {"Etapa": 4, "Medicado": False},
            "SEC": {"Etapa": 3, "Principal": False, "Medicado": False},
        }
        def group(feed, amount, silo="1"):
            return {"Pienso": feed, "LineasPienso": [{"Kilos": str(amount), "Silo": silo}]}
        self.assertEqual(active_stage(rows), 3)
        self.assertEqual(active_stage([{**rows[0], "Real": 0}]), 1)
        validate_program(program, [group("C-4", 1000), group("C-3", 6050)], feeds)
        with self.assertRaisesRegex(OrderError, "1050"):
            validate_program(program, [group("C-4", 1000), group("C-3", 5000)], feeds)
        validate_program(program, [group("SEC", 6000), group("SEC", 6000, "2")], feeds)
        with self.assertRaisesRegex(OrderError, "secundarios"):
            validate_program(program, [group("SEC", 7000), group("SEC", 6000, "2")], feeds)
        feeds["C-4"]["Medicado"] = True
        with self.assertRaisesRegex(OrderError, "medicado"):
            validate_program(program, [group("C-3", 6050), group("C-4", 1000)], feeds)
        rows[0]["Real"] = 33000
        with self.assertRaisesRegex(OrderError, "2000"):
            validate_program(program, [group("C-3", 5000)], feeds)

    def test_full_order_and_rejection_before_writes(self):
        farm = {"Granja": "0003", "Nombre": "Can Rovira", "Vigente": True}
        api = {
            "get_farms": Mock(return_value={"farms": [farm]}),
            "get_farm": Mock(return_value={"farm": farm}),
            "get_farm_lots": Mock(return_value={"lots": [{"Granja": "0003", "Lote": "04", "Estado": True}]}),
            "get_farm_silos": Mock(return_value={"silos": [
                {"Granja": "0003", "Silo": n, "Capacidad": 8000} for n in (1, 2)
            ]}),
            "get_farm_program": Mock(return_value={"program": {"program_type": "MADRES", "rows": [
                {"Pienso": "CM-20", "Silo": 1}, {"Pienso": "CM-20", "Silo": 2},
            ]}}),
            "get_piensos": Mock(return_value={"piensos": [
                {"Pienso": "CM-20", "Descripcion": "Reposición madres", "Etapa": None},
            ]}),
            "create_pedido": Mock(return_value={"pedido": {"pedido_id": 18}})
        }
        order = {"Granja": "Can Rovira", "Lineas": [{"Pienso": "ce eme veinte", "LineasPienso": [
            {"Kilos": "cinco mil", "Silo": "silo uno"}, {"Kilos": "1,234", "Silo": "dos"}
        ]}]}
        with patch("PedidoPienso.order_rules.madrid_now", return_value=ORDER_NOW):
            multiple = run_agent(PedidoPiensoAgent, api, "pide para dos granjas", {"Pedido": [order, order]})
            self.assertIn("sola granja", multiple["reply"])
            farm["Vigente"] = False
            inactive = run_agent(PedidoPiensoAgent, api, "pide pienso", {"Pedido": [order]})
            self.assertIn("no está vigente", inactive["reply"])
            farm["Vigente"] = True
            active_lot = api["get_farm_lots"].return_value["lots"][0]
            active_lot["Estado"] = False
            no_lot = run_agent(PedidoPiensoAgent, api, "pide pienso", {"Pedido": [order]})
            self.assertIn("no tiene un lote activo", no_lot["reply"])
            active_lot["Estado"] = True
            api["get_farm_lots"].return_value["lots"].append({"Granja": "0003", "Lote": "05", "Estado": True})
            needs_lot = run_agent(PedidoPiensoAgent, api, "pide pienso", {"Pedido": [order]})
            self.assertIn("04, 05", needs_lot["reply"])
            api["get_farm_lots"].return_value["lots"].pop()
            for lines, warning in (
                ([{"Kilos": "4999", "Silo": "1"}], "entre 5.000 y 27.000"),
                ([{"Kilos": "5000", "Silo": "1"}, {"Kilos": "5000", "Silo": "1"}], "admite 8000"),
                ([{"Kilos": "5000", "Silo": "3"}], "No encuentro silo"),
            ):
                invalid = deepcopy(order)
                invalid["Lineas"][0]["LineasPienso"] = lines
                rejected = run_agent(PedidoPiensoAgent, api, "pide pienso", {"Pedido": [invalid]})
                self.assertIn(warning, rejected["reply"])
            preview = run_agent(PedidoPiensoAgent, api, "pide pienso", {"Pedido": [order], "Estado": "PP_CREATE"})
            api["create_pedido"].assert_not_called()
            no = run_agent(PedidoPiensoAgent, api, "No confirmo", previous=preview["agent_state"])
            self.assertIn("cambiar", no["reply"])
            api["create_pedido"].assert_not_called()
            done = run_agent(PedidoPiensoAgent, api, "Sí, regístralo", previous=preview["agent_state"])
            self.assertIn("Pedido 18 creado.", done["reply"])
            event = json.loads(done["reply"].split("[[MEM1:", 1)[1][:-2])
            self.assertEqual(event["kg"], {"CM-20": 5001.234})
            api["create_pedido"].assert_called_once()
            saved = api["create_pedido"].call_args.kwargs
            self.assertEqual((saved["granja"], saved["lote_granja"], saved["fecha_pedido"]), ("0003", "04", "20261130"))
            self.assertEqual(saved["lines"][1], {"pienso": "CM-20", "kilos": 1.234, "silo": "2"})
            self.assertTrue(run_agent(PedidoPiensoAgent, api, "salir")["delete_conversation"])


class ReminderRulesTest(unittest.TestCase):
    def test_spoken_dates_times_and_elapsed_time(self):
        cases = {
            "Avísame dentro de diez minutos que revise el pienso": {"Fecha": "2026-11-27", "Hora": "12:40:00"},
            "en dos horas y treinta minutos": {"Fecha": "2026-11-27", "Hora": "15:00:00"},
            "mañana a las nueve y media": {"Fecha": "2026-11-28", "Hora": "09:30"},
            "hoy a las seis de la tarde": {"Fecha": "2026-11-27", "Hora": "18:00"},
            "esta tarde": {"Fecha": "2026-11-27"},
            "el día veinte de agosto de 2027 a mediodía": {"Fecha": "2027-08-20", "Hora": "12:00"},
        }
        for spoken, expected in cases.items():
            self.assertEqual(natural_schedule(spoken, ORDER_NOW), expected, spoken)
        dst = datetime(2027, 3, 28, 1, 55, tzinfo=MADRID)
        self.assertEqual(natural_schedule("en diez minutos", dst)["Hora"], "03:05:00")

    def test_reminder_requires_confirmation_and_valid_time(self):
        api = {"create_reminder": Mock(return_value={"reminder": {"reminder_id": 28}})}
        module = import_module("Recordatorios.ReminderAgent")
        with patch.object(module, "madrid_now", return_value=ORDER_NOW):
            preview = run_agent(ReminderAgent, api, "En diez minutos", {
                "Estado": "REM_CREATE", "Reminder": {"Tono": "tono99"},
            })
            api["create_reminder"].assert_not_called()
            self.assertIn("12:40", preview["reply"])
            self.assertIn("Alarma sin texto", preview["reply"])
            done = run_agent(ReminderAgent, api, "Todo correcto", previous=preview["agent_state"])
            self.assertTrue(done["delete_conversation"])
            api["create_reminder"].assert_called_once_with(text="", scheduled_at="2026-11-27 12:40", tone="tono1")
            for phrase in ("hoy a las seis", "el 31/02/2027 a las 12:00", "el 28/03/2027 a las 02:30", "esta tarde"):
                invalid = run_agent(ReminderAgent, api, phrase, {"Estado": "REM_CAPTURE"})
                self.assertNotIn("¿Confirmas?", invalid["reply"], phrase)
            api["create_reminder"].assert_called_once()
            exit_reply = run_agent(ReminderAgent, api, "salir", previous=preview["agent_state"])
            self.assertTrue(exit_reply["delete_conversation"])


class MandatoryMatrixTest(unittest.TestCase):
    def setUp(self):
        self.farm = {"Granja": "0003", "Nombre": "Can Rovira", "Vigente": True}
        self.silos = [
            {"Granja": "0003", "Silo": 1, "Capacidad": 27000},
            {"Granja": "0003", "Silo": 2, "Capacidad": 27000},
            {"Granja": "9999", "Silo": 3, "Capacidad": 27000},
        ]
        self.feeds = [
            {"Pienso": "CM-20", "Descripcion": "Reposición madres", "Etapa": None},
            {"Pienso": "CM-21", "Descripcion": "Lactación madres", "Etapa": None},
            {"Pienso": "CE-31", "Descripcion": "Crecimiento", "Etapa": 1},
        ]
        self.api = {
            "get_farms": Mock(return_value={"farms": [self.farm]}),
            "get_farm": Mock(return_value={"farm": self.farm}),
            "get_farm_lots": Mock(return_value={"lots": [
                {"Granja": "0003", "Lote": "04", "Estado": True},
                {"Granja": "0003", "Lote": "05", "Estado": False},
                {"Granja": "9999", "Lote": "06", "Estado": True},
            ]}),
            "get_farm_silos": Mock(return_value={"silos": self.silos}),
            "get_piensos": Mock(return_value={"piensos": self.feeds}),
            "get_farm_program": Mock(return_value={"program": {"program_type": "MADRES", "rows": [
                {"Pienso": "CM-20", "Silo": 1}, {"Pienso": "CM-20", "Silo": 2}, {"Pienso": "CM-21", "Silo": 2},
            ]}}),
            "create_pedido": Mock(return_value={"pedido": {"pedido_id": 18}}),
        }

    @staticmethod
    def order(*lines, farm="Can Rovira", lot=""):
        return {
            "Granja": farm, "LoteGranja": lot, "FechaPedido": "20261201",
            "Lineas": [
                {"Pienso": feed, "LineasPienso": [{"Silo": silo, "Kilos": amount}]}
                for feed, silo, amount in lines
            ],
        }

    def preview(self, order):
        return run_agent(PedidoPiensoAgent, self.api, "Quiero un pedido", {"Pedido": [order]})

    def test_rejects_unknown_farm_foreign_silo_inactive_lot_and_incompatible_feed(self):
        cases = [
            (self.order(("CM-20", 1, 5000), farm="Granja inexistente"), "No encuentro granja"),
            (self.order(("CM-20", 3, 5000)), "No encuentro silo"),
            (self.order(("CM-20", 1, 5000), lot="05"), "No encuentro lote"),
            (self.order(("CM-20", 1, 5000), lot="06"), "No encuentro lote"),
            (self.order(("CM-21", 1, 5000)), "no está permitido"),
            (self.order(("CE-31", 1, 5000)), "no está permitido"),
            (self.order(("CM-20", 1, 5000), ("CM-21", 2, 0)), "positiva"),
        ]
        for order, expected in cases:
            with self.subTest(expected=expected, order=order):
                result = self.preview(order)
                self.assertIn(expected, result["reply"])
                self.assertEqual(result["agent_state"]["ModelParms"]["Estado"], "PP_CAPTURE")
        self.api["create_pedido"].assert_not_called()

    def test_accepts_exact_limits_and_multiple_feeds_without_creating_early(self):
        for order in (
            self.order(("CM-20", 1, 5000)),
            self.order(("CM-20", 1, 17000), ("CM-20", 2, 4000), ("CM-21", 2, 6000)),
        ):
            with self.subTest(order=order):
                result = self.preview(order)
                self.assertEqual(result["agent_state"]["ModelParms"]["Estado"], "PP_CONFIRM")
        self.api["create_pedido"].assert_not_called()

    def test_revalidates_capacity_and_lot_on_confirmation(self):
        order = self.order(("CM-20", 1, 6000))
        preview = self.preview(order)
        self.silos[0]["Capacidad"] = 5000
        result = run_agent(PedidoPiensoAgent, self.api, "Sí", previous=preview["agent_state"])
        self.assertIn("admite 5000", result["reply"])
        self.silos[0]["Capacidad"] = 27000
        self.api["get_farm_lots"].return_value["lots"][0]["Estado"] = False
        result = run_agent(PedidoPiensoAgent, self.api, "Sí", previous=preview["agent_state"])
        self.assertIn("no tiene un lote activo", result["reply"])
        self.api["create_pedido"].assert_not_called()

    def test_stage_info_leaves_draft_intact(self):
        preview = self.preview(self.order(("CM-20", 1, 6000)))
        self.api["get_farm_program"].return_value = {"program": {"program_type": "ENGORDE", "rows": [
            {"Etapa": 1, "Pienso": "CE-31", "Real": 1000, "Prevista": 5000},
            {"Etapa": 2, "Pienso": "CE-32", "Real": 0, "Prevista": 8000},
        ]}}
        result = run_agent(PedidoPiensoAgent, self.api, "¿Qué etapa tiene Can Rovira?", {
            "Estado": "PP_INFO_PROGRAM", "Pedido": [{"Granja": "Can Rovira"}],
        }, preview["agent_state"])
        self.assertIn("etapa 1, pienso CE-31", result["reply"])
        self.assertIn("4000 kg", result["reply"])
        self.assertEqual(
            result["agent_state"]["ModelParms"]["Pedido"], preview["agent_state"]["ModelParms"]["Pedido"],
        )
        self.api["create_pedido"].assert_not_called()
        standalone = run_agent(PedidoPiensoAgent, self.api, "¿Qué etapa tiene Can Rovira?", {
            "Estado": "PP_INFO_PROGRAM", "Pedido": [{"Granja": "Can Rovira"}],
        })
        self.assertTrue(standalone["delete_conversation"])
        self.assertIn("etapa 1", standalone["reply"])

    def test_reports_stage_as_soon_as_farm_is_recognized(self):
        self.api["get_farm_program"].return_value = {"program": {"program_type": "ENGORDE", "rows": [
            {"Etapa": 2, "Pienso": "CE-31", "Real": 2100.0, "Prevista": 5000.0},
        ]}}
        result = self.preview(self.order())
        self.assertIn("Etapa 2, pienso CE-31", result["reply"])
        self.assertIn("2900 kg", result["reply"])
        self.assertIn("¿Qué pienso", result["reply"])
        self.assertEqual(result["agent_state"]["ModelParms"]["GranjaInformada"], "0003")

    def test_split_balances_small_remainder_and_requires_confirmation(self):
        order = self.order(("CM-20", 1, 26000), ("CM-21", 2, 1001))
        preview = self.preview(order)
        parts = preview["agent_state"]["ModelParms"]["Partes"]
        totals = [sum(line["kilos"] for line in PedidoPiensoAgent.order_lines(part)) for part in parts]
        self.assertEqual(totals, [22001, 5000])
        self.api["create_pedido"].assert_not_called()
        self.api["create_pedido"].side_effect = [{"pedido": {"pedido_id": 18}}, {"pedido": {"pedido_id": 19}}]
        confirmed = run_agent(PedidoPiensoAgent, self.api, "Sí", previous=preview["agent_state"])
        self.assertIn("Pedidos creados: 18, 19", confirmed["reply"])
        event = json.loads(confirmed["reply"].split("[[MEM1:", 1)[1][:-2])
        self.assertEqual(event["orders"], [
            ["18", 22001.0, {"CM-20": 22001.0}],
            ["19", 5000.0, {"CM-20": 3999.0, "CM-21": 1001.0}],
        ])
        self.assertTrue(confirmed["delete_conversation"])
        self.assertEqual(self.api["create_pedido"].call_count, 2)

    def test_split_failure_blocks_repeat(self):
        preview = self.preview(self.order(("CM-20", 1, 26000), ("CM-21", 2, 1001)))
        self.api["create_pedido"].side_effect = [{"pedido": {"pedido_id": 18}}, TimeoutError]
        failed = run_agent(PedidoPiensoAgent, self.api, "Sí", previous=preview["agent_state"])
        self.assertIn("confirmados: 18", failed["reply"])
        again = run_agent(PedidoPiensoAgent, self.api, "Sí", previous=failed["agent_state"])
        self.assertIn("sin verificar", again["reply"])
        self.assertEqual(self.api["create_pedido"].call_count, 2)

    def test_split_engorde_validates_each_part_against_projected_consumption(self):
        self.feeds[:] = [
            {"Pienso": "CE-31", "Descripcion": "Crecimiento", "Etapa": 1, "Medicado": False},
            {"Pienso": "CE-32", "Descripcion": "Cebo", "Etapa": 2, "Medicado": False},
        ]
        rows = [
            {"Etapa": 1, "Pienso": "CE-31", "Real": 1000.0, "Prevista": 20000.0, "DesvioInf": 25.0, "Desvio": 50.0},
            {"Etapa": 2, "Pienso": "CE-32", "Real": 0.0, "Prevista": 20000.0, "DesvioInf": 25.0, "Desvio": 50.0},
        ]
        self.api["get_farm_program"].return_value = {"program": {"program_type": "ENGORDE", "rows": rows}}
        preview = self.preview(self.order(("CE-32", 2, 10000), ("CE-31", 1, 20000)))
        parts = preview["agent_state"]["ModelParms"]["Partes"]
        self.assertEqual([item["pienso"] for item in PedidoPiensoAgent.order_lines(parts[0])], ["CE-31", "CE-32"])
        self.assertEqual(rows[0]["Real"], 1000.0)
        blocked = self.preview(self.order(("CE-32", 2, 20000), ("CE-31", 1, 10000)))
        self.assertIn("Faltan 4000 kg", blocked["reply"])
        self.api["create_pedido"].assert_not_called()

    def test_cancel_reminder_selects_unambiguously_and_waits_for_confirmation(self):
        api = {
            "list_reminders": Mock(return_value={"reminders": [
                {"reminder_id": "28", "text": "Vaciar la cuadra", "scheduled_at": "2026-11-28T10:00:00"},
                {"reminder_id": "29", "text": "Vaciar el silo", "scheduled_at": "2026-11-28T12:00:00"},
            ]}),
            "cancel_reminder": Mock(return_value={"updated": True}),
        }
        ambiguous = run_agent(ReminderAgent, api, "Cancela el aviso de vaciar", {"Estado": "REM_CANCEL"})
        self.assertIn("28, 29", ambiguous["reply"])
        preview = run_agent(ReminderAgent, api, "veintiocho", previous=ambiguous["agent_state"])
        self.assertIn("¿Confirmas cancelar el aviso 28", preview["reply"])
        api["cancel_reminder"].assert_not_called()
        cancelled = run_agent(ReminderAgent, api, "Sí", previous=preview["agent_state"])
        self.assertIn("Aviso 28 cancelado", cancelled["reply"])
        self.assertTrue(cancelled["delete_conversation"])
        api["cancel_reminder"].assert_called_once_with("28")

    def test_reminder_transcription_and_cross_agent_phrases(self):
        api = {"create_reminder": Mock()}
        module = import_module("Recordatorios.ReminderAgent")
        self.assertEqual(requested_agent("Avísame dentro de 10 minutos"), "Recordatorios")
        self.assertEqual(requested_agent("Quiero pedir, pienso."), "PedidoPienso")
        with patch.object(module, "madrid_now", return_value=ORDER_NOW):
            incomplete = run_agent(ReminderAgent, api, "Ponme un recordatorio para mañana.", {
                "Estado": "REM_CAPTURE", "Reminder": {},
            })
            noise = run_agent(ReminderAgent, api, "Kirchner, Kirchner TV.", {
                "Estado": "REM_CAPTURE", "Reminder": {"Texto": "Kirchner, Kirchner TV.", "Hora": "11:00"},
            }, incomplete["agent_state"])
            self.assertEqual(noise["agent_state"]["ModelParms"]["Reminder"]["Texto"], "")
            self.assertIn("¿A qué hora", noise["reply"])
            relative = run_agent(ReminderAgent, api, "Ponme un recordatorio para cinco minutos.", {
                "Estado": "REM_CAPTURE", "Reminder": {},
            })
            self.assertIn("12:35", relative["reply"])
            exact = run_agent(ReminderAgent, api,
                "Avísame dentro de 10 minutos que tengo que vaciar la cuadra con el tono 2.", {
                    "Estado": "REM_CAPTURE",
                    "Reminder": {"Texto": "Tengo que vaciar la cuadra con el tono 2.", "Tono": "tono1"},
                })
            self.assertIn("12:40", exact["reply"])
            self.assertIn("tono2", exact["reply"])
            self.assertNotIn("con el tono", exact["reply"])
            recorded = run_agent(ReminderAgent, api,
                "Avísame dentro de 10 minutos que tengo que vaciar la cuadra con etono 2.", {
                    "Estado": "REM_CAPTURE",
                    "Reminder": {"Texto": "Tengo que vaciar la cuadra con etono 2.", "Tono": "tono1"},
                })
            self.assertEqual(recorded["agent_state"]["ModelParms"]["Reminder"]["Texto"], "tengo que vaciar la cuadra")
            self.assertEqual(recorded["agent_state"]["ModelParms"]["Reminder"]["Tono"], "tono2")
        api["create_reminder"].assert_not_called()

    def test_reminder_edits_timeout_and_tones(self):
        api = {"create_reminder": Mock(return_value={"reminder": {"reminder_id": 28}})}
        module = import_module("Recordatorios.ReminderAgent")
        with patch.object(module, "madrid_now", return_value=ORDER_NOW):
            for requested, resolved in [("tono1", "tono1"), ("tono2", "tono2"), ("tono3", "tono3"), ("", "tono1")]:
                draft = run_agent(ReminderAgent, api, "Mañana a las nueve", {
                    "Estado": "REM_CAPTURE", "Reminder": {"Texto": "Vaciar cuadra", "Tono": requested},
                })
                self.assertIn(resolved, draft["reply"])
                corrected = run_agent(ReminderAgent, api, "Mejor a las diez y media", {
                    "Estado": "REM_CAPTURE", "Reminder": {},
                }, draft["agent_state"])
                self.assertIn("10:30", corrected["reply"])
                self.assertIn("Vaciar cuadra", corrected["reply"])
                self.assertIn("¿Confirmas?", corrected["reply"])
            api["create_reminder"].assert_not_called()
        after_time = datetime(2026, 11, 28, 11, 0, tzinfo=MADRID)
        with patch.object(module, "madrid_now", return_value=after_time):
            expired = run_agent(ReminderAgent, api, "Sí", previous=corrected["agent_state"])
            self.assertIn("futuro", expired["reply"])
        api["create_reminder"].assert_not_called()


if __name__ == "__main__":
    unittest.main()
