import unittest

from dashboard.alerts import AlertEngine


def config():
    return {
        "monitoring": {
            "event_cooldown_seconds": 0,
            "on_zero_current_delay_seconds": 0,
            "near_zero_current_a": 0.05,
            "off_current_warning_a": 0.1,
            "pump_voltage_min_v": 10.5,
            "pump_voltage_max_v": 14.5,
        },
        "soil_calibration": {"adc_dry": None, "adc_wet": None},
    }


class AlertTests(unittest.TestCase):
    def setUp(self):
        self.events = []
        self.engine = AlertEngine(config(), lambda *args: self.events.append(args))

    def codes(self):
        return {event[1] for event in self.events}

    def test_on_tanpa_arus_dan_tegangan_rendah(self):
        self.engine.evaluate({
            "relay_command": "ON", "pump_current_a": 0.0, "pump_voltage_v": 0.8,
            "ina219_ok": True, "soil_ok": True, "soil_adc": 2200,
        })
        self.assertIn("pump_no_current", self.codes())
        self.assertIn("pump_voltage_outside", self.codes())

    def test_off_08_volt_tidak_memicu_batas_tegangan(self):
        self.engine.evaluate({
            "relay_command": "OFF", "pump_current_a": -0.001, "pump_voltage_v": 0.8,
            "ina219_ok": True, "soil_ok": True, "soil_adc": 2200,
        })
        self.assertNotIn("pump_voltage_outside", self.codes())
        self.assertNotIn("current_while_off", self.codes())

    def test_rentang_kalibrasi_dari_firmware(self):
        self.engine.evaluate({
            "relay_command": "OFF", "pump_current_a": 0, "pump_voltage_v": 0,
            "ina219_ok": True, "soil_ok": True, "soil_adc": 3500,
            "soil_adc_dry": 3000, "soil_adc_wet": 1600,
        })
        self.assertIn("soil_outside_calibration", self.codes())

    def test_ina_gagal(self):
        self.engine.evaluate({"relay_command": "OFF", "ina219_ok": False, "soil_ok": True})
        self.assertIn("ina219_failed", self.codes())


if __name__ == "__main__":
    unittest.main()

