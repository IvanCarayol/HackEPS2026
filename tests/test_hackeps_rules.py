import unittest
from copy import deepcopy
from datetime import datetime
from decimal import Decimal
from importlib import import_module
from unittest.mock import Mock, patch

from agent_input import MADRID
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


if __name__ == "__main__":
    unittest.main()
