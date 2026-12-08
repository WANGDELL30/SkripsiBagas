import csv
import io
import json
import tempfile
import time
import unittest
from pathlib import Path
from unittest.mock import patch

from dashboard.parser import SampleParseError, parse_json_line
from dashboard.web import create_app


class CahayaTests(unittest.TestCase):
    def test_validasi_lux(self):
        self.assertIsNone(parse_json_line('{"soil_adc":123}').light_lux)
        for invalid in (-1, "100", True, float("inf")):
            with self.subTest(invalid=invalid), self.assertRaises(SampleParseError):
                parse_json_line(json.dumps({"light_lux": invalid}))

    def test_serial_hardware_ke_status_riwayat_csv(self):
        samples = iter([
            b"BH1750: OK\n",
            b'{"light_lux":null,"bh1750_ok":null}\n',
            b'{"light_lux":0,"bh1750_ok":true}\n',
            b'{"light_lux":null,"bh1750_ok":false}\n',
            b'{"light_lux":123.45,"bh1750_ok":true,"relay2_on":false}\n',
        ])

        def readline():
            time.sleep(0.005)
            return next(samples, b"")

        with tempfile.TemporaryDirectory() as folder, patch("dashboard.runtime.serial.Serial") as port:
            base = Path(folder)
            project = Path(__file__).resolve().parents[1]
            (base / "config.json").write_bytes((project / "config.json").read_bytes())
            port.return_value.readline.side_effect = readline
            app = create_app(base, mode="hardware", port="TEST")
            client = app.test_client()
            runtime = app.config["DASHBOARD_RUNTIME"]
            try:
                deadline = time.monotonic() + 4
                while time.monotonic() < deadline:
                    status = client.get("/api/status").get_json()
                    if (status["latest"] or {}).get("light_lux") == 123.45:
                        break
                    time.sleep(0.02)
                self.assertEqual(status["latest"]["source"], "hardware")
                self.assertIs(status["latest"]["bh1750_ok"], True)
                history = client.get("/api/history").get_json()["samples"]
                self.assertEqual([s["light_lux"] for s in history], [None, 0, None, 123.45])
                self.assertIn("bh1750_failed", {e["code"] for e in status["events"]})
                csv_text = client.get("/api/export.csv").data.decode("utf-8-sig")
                self.assertEqual([r["light_lux"] for r in csv.DictReader(io.StringIO(csv_text))],
                                 ["", "0.0", "", "123.45"])
                with patch("dashboard.runtime.time.time", return_value=time.time() + 6):
                    self.assertIsNone(client.get("/api/status").get_json()["latest"])
                port.return_value.write.assert_not_called()
            finally:
                runtime.stop()
