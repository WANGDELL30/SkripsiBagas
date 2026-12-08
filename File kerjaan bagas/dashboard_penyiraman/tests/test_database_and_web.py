import json
import tempfile
import time
import unittest
from pathlib import Path

from dashboard.database import Database
from dashboard.web import create_app


SAMPLE = {
    "soil_percent": 78.5, "soil_adc": 2200, "relay_command": "ON",
    "pump_voltage_v": 12.0, "pump_current_a": 0.4, "pump_power_w": 4.8,
    "ina219_ok": True, "soil_ok": True, "soil_adc_dry": 3000,
    "soil_adc_wet": 1600, "automation_armed": True,
}


class DatabaseTests(unittest.TestCase):
    def test_simpan_baca_dan_csv(self):
        with tempfile.TemporaryDirectory() as folder:
            db = Database(Path(folder) / "uji.sqlite3")
            db.insert_sample("2026-11-12T12:00:00+07:00", 1000, "hardware", SAMPLE)
            db.insert_weather("2026-11-12T11:59:00+07:00", 900, "cerah", "manual")
            self.assertEqual(db.latest_sample()["soil_adc"], 2200)
            csv_text = db.export_csv()
            self.assertIn("data_eksperimen", csv_text.replace("hardware", "data_eksperimen"))
            self.assertIn("cerah", csv_text)

    def test_history_dibatasi(self):
        with tempfile.TemporaryDirectory() as folder:
            db = Database(Path(folder) / "uji.sqlite3")
            for index in range(40):
                db.insert_sample("2026-11-12T12:00:00+07:00", 1000 + index, "demo", SAMPLE)
            rows = db.history(0, 10)
            self.assertLessEqual(len(rows), 10)
            self.assertEqual(rows[-1]["epoch_ms"], 1039)


class DemoWebTests(unittest.TestCase):
    def test_perintah_relay_melintasi_batas_zoom_dan_jeda(self):
        with tempfile.TemporaryDirectory() as folder:
            db = Database(Path(folder) / "uji.sqlite3")
            for ms, command, current in [(1, "OFF", 42), (2, "ON", 0), (3, "ON", None),
                                         (4, "OFF", -.01), (5, None, None), (6, "ON", .4),
                                         (10006, "OFF", 0)]:
                db.insert_sample("uji", ms, "hardware", {"relay_command": command, "pump_current_a": current})
            report = db.interval_analysis(2, 10006, 5000)
            self.assertEqual(report["relay_changes"], [{"epoch_ms": 2, "command": "ON"},
                                                       {"epoch_ms": 4, "command": "OFF"}])
            self.assertEqual(report["relay_change_count"], 2)
            current = report["statistics"]["pump_current_a"]
            self.assertEqual((current["min"], current["max"], current["count"]), (-.01, .4, 4))
            self.assertAlmostEqual(current["avg"], .39 / 4)
            self.assertIsNone(report["statistics"]["light_lux"]["avg"])
            self.assertEqual(db.interval_analysis(7, 8, 5000)["statistics"]["pump_current_a"]["count"], 0)

    def test_zoom_mengambil_sampel_asli_dalam_interval(self):
        with tempfile.TemporaryDirectory() as folder:
            base = Path(folder)
            config = json.loads((Path(__file__).resolve().parents[1] / "config.json").read_text("utf-8"))
            config["storage"]["max_history_points"] = 5
            (base / "config.json").write_text(json.dumps(config), encoding="utf-8")
            app = create_app(base, start_runtime=False)
            for stamp in range(30):
                app.config["DASHBOARD_DB"].insert_sample("uji", stamp, "demo", {"light_lux": stamp + .25})
            client = app.test_client()
            url = "/api/history?range=15m&start_ms="
            overview = client.get(url + "0&end_ms=29").get_json()
            self.assertLessEqual(len(overview["samples"]), 5)
            self.assertEqual(overview["statistics"]["light_lux"], {"count": 30, "min": .25, "max": 29.25, "avg": 14.75})
            detail = client.get(url + "11&end_ms=14").get_json()
            self.assertEqual([r["light_lux"] for r in detail["samples"]], [11.25, 12.25, 13.25, 14.25])
            self.assertEqual((detail["start_ms"], detail["end_ms"]), (11, 14))
            self.assertEqual(detail["statistics"]["light_lux"]["count"], 4)
            for interval in ("9&end_ms=9", "100", "1&end_ms=abc", "0&end_ms=900001"):
                self.assertEqual(client.get(url + interval).status_code, 400)

    def test_demo_endpoint_dan_database_terpisah(self):
        with tempfile.TemporaryDirectory() as folder:
            base = Path(folder)
            config = {
                "serial": {"port": None, "baudrate": 115200, "timeout_seconds": 0.1, "reconnect_seconds": 0.1},
                "monitoring": {
                    "stale_after_seconds": 5, "near_zero_current_a": 0.05,
                    "on_zero_current_delay_seconds": 4, "off_current_warning_a": 0.1,
                    "pump_voltage_min_v": 10.5, "pump_voltage_max_v": 14.5,
                    "event_cooldown_seconds": 30,
                },
                "soil_calibration": {"adc_wet": None, "adc_dry": None},
                "storage": {"hardware_database": "data/hardware.sqlite3", "demo_database": "data/demo.sqlite3", "max_history_points": 900},
            }
            (base / "config.json").write_text(json.dumps(config), encoding="utf-8")
            app = create_app(base, mode="demo", start_runtime=True)
            runtime = app.config["DASHBOARD_RUNTIME"]
            try:
                time.sleep(1.15)
                client = app.test_client()
                health = client.get("/api/health").get_json()
                status = client.get("/api/status").get_json()
                self.assertEqual(health["mode"], "demo")
                self.assertEqual(status["mode"], "demo")
                self.assertIsNotNone(status["latest"])
                self.assertTrue((base / "data" / "demo.sqlite3").exists())
                self.assertFalse((base / "data" / "hardware.sqlite3").exists())
                response = client.post("/api/weather", json={"condition": "mendung", "note": "manual"})
                self.assertEqual(response.status_code, 200)
                self.assertIn("simulasi_demo.csv", client.get("/api/export.csv").headers["Content-Disposition"])
            finally:
                runtime.stop()


if __name__ == "__main__":
    unittest.main()

