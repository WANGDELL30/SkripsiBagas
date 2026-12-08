import json
import math
from dataclasses import dataclass
from typing import Any


class SampleParseError(ValueError):
    """Baris JSON ada, tetapi tidak memenuhi kontrak data."""


@dataclass(frozen=True)
class Sample:
    soil_percent: float | None
    soil_adc: int | None
    relay_command: str | None
    pump_voltage_v: float | None
    pump_current_a: float | None
    pump_power_w: float | None
    ina219_ok: bool | None
    soil_ok: bool | None
    soil_adc_dry: int | None
    soil_adc_wet: int | None
    automation_armed: bool | None
    light_lux: float | None
    bh1750_ok: bool | None
    relay2_on: bool | None

    def as_dict(self) -> dict[str, Any]:
        return self.__dict__.copy()


FIELDS = {
    "soil_percent",
    "soil_adc",
    "relay_command",
    "pump_voltage_v",
    "pump_current_a",
    "pump_power_w",
    "ina219_ok",
    "soil_ok",
    "soil_adc_dry",
    "soil_adc_wet",
    "automation_armed",
    "light_lux",
    "bh1750_ok",
    "relay2_on",
}


def _number(value: Any, name: str, minimum: float | None = None, maximum: float | None = None) -> float | None:
    if value is None:
        return None
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise SampleParseError(f"{name} harus berupa angka atau null")
    number = float(value)
    if not math.isfinite(number):
        raise SampleParseError(f"{name} harus berupa angka berhingga")
    if minimum is not None and number < minimum:
        raise SampleParseError(f"{name} di bawah batas valid {minimum}")
    if maximum is not None and number > maximum:
        raise SampleParseError(f"{name} di atas batas valid {maximum}")
    return number


def _boolean(value: Any, name: str) -> bool | None:
    if value is None:
        return None
    if not isinstance(value, bool):
        raise SampleParseError(f"{name} harus true, false, atau null")
    return value


def parse_json_line(line: str) -> Sample | None:
    """Mengabaikan log non-JSON; menolak JSON yang schema-nya salah."""
    stripped = line.strip()
    if not stripped.startswith("{"):
        return None
    try:
        payload = json.loads(stripped)
    except json.JSONDecodeError as exc:
        raise SampleParseError(f"JSON tidak valid: {exc.msg}") from exc
    if not isinstance(payload, dict):
        raise SampleParseError("Sampel harus berupa objek JSON")
    if not FIELDS.intersection(payload):
        raise SampleParseError("Tidak ada field sensor yang dikenali")

    relay = payload.get("relay_command")
    if relay is not None:
        if not isinstance(relay, str) or relay.upper() not in {"ON", "OFF"}:
            raise SampleParseError("relay_command harus ON, OFF, atau null")
        relay = relay.upper()

    adc = _number(payload.get("soil_adc"), "soil_adc", 0, 65535)
    adc_dry = _number(payload.get("soil_adc_dry"), "soil_adc_dry", 0, 4095)
    adc_wet = _number(payload.get("soil_adc_wet"), "soil_adc_wet", 0, 4095)
    light = _number(payload.get("light_lux"), "light_lux", 0)
    light_ok = _boolean(payload.get("bh1750_ok"), "bh1750_ok")
    if light_ok is False and light is not None:
        raise SampleParseError("light_lux harus null saat BH1750 gagal")
    return Sample(
        light_lux=light, bh1750_ok=light_ok,
        relay2_on=_boolean(payload.get("relay2_on"), "relay2_on"),
        soil_percent=_number(payload.get("soil_percent"), "soil_percent", 0, 100),
        soil_adc=int(adc) if adc is not None else None,
        relay_command=relay,
        pump_voltage_v=_number(payload.get("pump_voltage_v"), "pump_voltage_v", -100, 100),
        pump_current_a=_number(payload.get("pump_current_a"), "pump_current_a", -100, 100),
        pump_power_w=_number(payload.get("pump_power_w"), "pump_power_w", -2000, 2000),
        ina219_ok=_boolean(payload.get("ina219_ok"), "ina219_ok"),
        soil_ok=_boolean(payload.get("soil_ok"), "soil_ok"),
        soil_adc_dry=int(adc_dry) if adc_dry is not None else None,
        soil_adc_wet=int(adc_wet) if adc_wet is not None else None,
        automation_armed=_boolean(payload.get("automation_armed"), "automation_armed"),
    )

