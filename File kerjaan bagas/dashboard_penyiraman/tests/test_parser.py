import unittest

from dashboard.parser import SampleParseError, parse_json_line


class ParserTests(unittest.TestCase):
    def test_log_biasa_diabaikan(self):
        self.assertIsNone(parse_json_line("ADC:2000 | Soil:80%"))

    def test_sampel_valid_dan_arus_negatif_kecil(self):
        sample = parse_json_line(
            '{"soil_percent":79.5,"soil_adc":2200,"relay_command":"OFF",'
            '"pump_voltage_v":0.796,"pump_current_a":-0.001,"pump_power_w":-0.0,'
            '"ina219_ok":true,"soil_ok":true,"soil_adc_dry":3000,'
            '"soil_adc_wet":1600,"automation_armed":true}'
        )
        self.assertEqual(sample.relay_command, "OFF")
        self.assertAlmostEqual(sample.pump_current_a, -0.001)
        self.assertEqual(sample.soil_adc_dry, 3000)

    def test_json_rusak_ditolak(self):
        with self.assertRaises(SampleParseError):
            parse_json_line('{"soil_percent":')

    def test_status_relay_tidak_valid_ditolak(self):
        with self.assertRaises(SampleParseError):
            parse_json_line('{"relay_command":"NYALA"}')

    def test_null_bukan_nol(self):
        sample = parse_json_line('{"soil_percent":null,"pump_voltage_v":null}')
        self.assertIsNone(sample.soil_percent)
        self.assertIsNone(sample.pump_voltage_v)


if __name__ == "__main__":
    unittest.main()

