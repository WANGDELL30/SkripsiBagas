import threading
import time
from typing import Any, Callable


class AlertEngine:
    def __init__(self, config: dict[str, Any], emit: Callable[..., None]):
        self.config = config
        self.emit = emit
        self._last_emitted: dict[str, float] = {}
        self._relay_on_since: float | None = None
        self._lock = threading.Lock()

    def notify(self, code: str, level: str, message: str, cause: str, action: str, force: bool = False) -> None:
        now = time.monotonic()
        cooldown = float(self.config["monitoring"]["event_cooldown_seconds"])
        with self._lock:
            if not force and now - self._last_emitted.get(code, -1e9) < cooldown:
                return
            self._last_emitted[code] = now
        self.emit(level, code, message, cause, action)

    def evaluate(self, sample: dict[str, Any]) -> None:
        if sample.get("bh1750_ok") is False:
            self.notify("bh1750_failed", "warning", "BH1750 tidak terbaca",
                        "Firmware melaporkan kegagalan pembacaan cahaya.",
                        "Periksa daya, alamat I2C, SDA GPIO21 dan SCL GPIO22.")
        monitor = self.config["monitoring"]
        relay = sample.get("relay_command")
        current = sample.get("pump_current_a")
        voltage = sample.get("pump_voltage_v")

        if sample.get("ina219_ok") is False:
            self.notify(
                "ina219_failed", "error", "INA219 tidak terbaca; cek VCC, GND, SDA, SCL",
                "Firmware melaporkan inisialisasi atau pembacaan INA219 gagal.",
                "Matikan daya dengan aman, lalu periksa VCC, GND, SDA GPIO21, dan SCL GPIO22."
            )
        if sample.get("soil_ok") is False:
            self.notify(
                "soil_failed", "warning", "Sensor soil melaporkan kegagalan",
                "Status kegagalan dikirim oleh firmware.",
                "Periksa daya, konektor sinyal GPIO34, dan pembacaan ADC di Serial Monitor."
            )

        adc = sample.get("soil_adc")
        calibration = self.config["soil_calibration"]
        wet = sample.get("soil_adc_wet") if sample.get("soil_adc_wet") is not None else calibration.get("adc_wet")
        dry = sample.get("soil_adc_dry") if sample.get("soil_adc_dry") is not None else calibration.get("adc_dry")
        if adc is not None and wet is not None and dry is not None:
            low, high = sorted((int(wet), int(dry)))
            if adc < low or adc > high:
                self.notify(
                    "soil_outside_calibration", "warning", "ADC soil di luar rentang kalibrasi",
                    f"ADC {adc} berada di luar rentang pengguna {low}–{high}.",
                    "Periksa sensor/kabel dan pastikan nilai adc_wet serta adc_dry sesuai kalibrasi terbaru."
                )

        now = time.monotonic()
        if relay == "ON":
            if self._relay_on_since is None:
                self._relay_on_since = now
            delay = float(monitor["on_zero_current_delay_seconds"])
            if current is not None and now - self._relay_on_since >= delay and abs(current) < float(monitor["near_zero_current_a"]):
                self.notify(
                    "pump_no_current", "warning", "Pompa mungkin tidak mendapat daya",
                    "Perintah relay ON tetapi arus tetap hampir nol setelah jeda; ini hanya indikasi, bukan bukti kabel tertentu putus.",
                    "Cek jalur relay, INA219, pompa, sekering, dan baterai."
                )
            if voltage is not None and not (float(monitor["pump_voltage_min_v"]) <= voltage <= float(monitor["pump_voltage_max_v"])):
                self.notify(
                    "pump_voltage_outside", "warning", "Tegangan pompa di luar batas konfigurasi",
                    f"Saat ON terbaca {voltage:.2f} V, di luar {monitor['pump_voltage_min_v']}–{monitor['pump_voltage_max_v']} V.",
                    "Sesuaikan batas dengan hasil ukur sistem, lalu cek baterai, sambungan, dan beban."
                )
        else:
            self._relay_on_since = None
            if relay == "OFF" and current is not None and abs(current) >= float(monitor["off_current_warning_a"]):
                self.notify(
                    "current_while_off", "warning", "Arus terdeteksi saat pompa diperintahkan OFF",
                    "Arus signifikan terbaca walau perintah relay OFF; status perintah tidak membuktikan kontak fisik relay terbuka.",
                    "Cek kabel, kontak relay, penempatan INA219, dan offset pengukuran."
                )

        if sample.get("ina219_ok") is None:
            self.notify(
                "ina219_unknown", "info", "Status inisialisasi INA219 belum diketahui",
                "Firmware belum mengirim field ina219_ok.",
                "Tambahkan field ina219_ok pada keluaran JSON firmware."
            )

