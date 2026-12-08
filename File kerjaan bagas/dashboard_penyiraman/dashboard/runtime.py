import math
import random
import threading
import time
from datetime import datetime, timedelta, timezone
from typing import Any
from zoneinfo import ZoneInfo, ZoneInfoNotFoundError

from .alerts import AlertEngine
from .database import Database
from .parser import SampleParseError, parse_json_line

try:
    import serial
    from serial.tools import list_ports
except ImportError:  # pragma: no cover
    serial = None
    list_ports = None


try:
    JAKARTA = ZoneInfo("Asia/Jakarta")
except ZoneInfoNotFoundError:  # Windows minimal tanpa paket tzdata
    JAKARTA = timezone(timedelta(hours=7), name="Asia/Jakarta")


def now_stamp() -> tuple[str, int]:
    now = datetime.now(JAKARTA)
    return now.isoformat(timespec="milliseconds"), int(now.timestamp() * 1000)


class Runtime:
    def __init__(self, mode: str, config: dict[str, Any], database: Database, port: str | None = None):
        self.mode = mode
        self.config = config
        self.db = database
        self.port = port or config["serial"].get("port")
        self.connection_state = "simulasi" if mode == "demo" else "belum_terhubung"
        self.connection_detail = "Data simulasi terpisah dari data eksperimen." if mode == "demo" else "Pilih COM port untuk mulai."
        self.last_sample_monotonic: float | None = None
        self._last_stale_event = False
        self._stop = threading.Event()
        self._port_changed = threading.Event()
        self._serial_handle = None
        self._serial_lock = threading.Lock()
        self._connected_since: float | None = None
        self._thread: threading.Thread | None = None
        self.alerts = AlertEngine(config, self._emit_event)

    def start(self) -> None:
        if self._thread and self._thread.is_alive():
            return
        target = self._demo_loop if self.mode == "demo" else self._serial_loop
        self._thread = threading.Thread(target=target, name=f"runtime-{self.mode}", daemon=True)
        self._thread.start()

    def stop(self) -> None:
        self._stop.set()
        self._close_serial()
        if self._thread:
            self._thread.join(timeout=2)

    def available_ports(self) -> list[dict[str, str]]:
        if list_ports is None:
            return []
        ports = [{"device": p.device, "description": p.description} for p in list_ports.comports()]
        if self.mode == "hardware" and not ports:
            self.alerts.notify(
                "com_unavailable", "warning", "ESP32 terputus / COM port tidak tersedia",
                "Windows tidak melaporkan COM port serial yang dapat dipilih.",
                "Cek kabel USB dan driver, lalu klik Muat ulang."
            )
        return ports

    def select_port(self, port: str) -> None:
        if self.mode == "demo":
            raise ValueError("Mode DEMO tidak memakai COM port")
        available = {item["device"] for item in self.available_ports()}
        if port not in available:
            self.alerts.notify(
                "selected_com_unavailable", "warning", "COM port yang dipilih tidak tersedia",
                f"Port {port} tidak ditemukan pada daftar port Windows saat ini.",
                "Cek kabel/driver lalu muat ulang daftar COM port."
            )
            raise ValueError(f"Port {port} tidak tersedia")
        self.port = port
        self.connection_state = "menghubungkan"
        self.connection_detail = f"Membuka {port} pada 115200 baud…"
        self._port_changed.set()
        self._close_serial()

    def _emit_event(self, level: str, code: str, message: str, cause: str, action: str) -> None:
        stamp, epoch = now_stamp()
        self.db.insert_event(stamp, epoch, level, code, message, cause, action)

    def _store(self, sample: dict[str, Any]) -> None:
        stamp, epoch = now_stamp()
        self.db.insert_sample(stamp, epoch, self.mode, sample)
        self.last_sample_monotonic = time.monotonic()
        self._last_stale_event = False
        self.alerts.evaluate(sample)

    def _demo_loop(self) -> None:
        tick = 0
        while not self._stop.wait(1.0):
            tick += 1
            phase = tick / 18
            soil = 79.4 + 3.8 * math.sin(phase)
            relay = "ON" if soil < 79 else "OFF" if soil >= 80 else ("ON" if math.sin(phase - 0.2) < 0 else "OFF")
            current = max(0.0, 0.46 + random.uniform(-0.025, 0.025)) if relay == "ON" else max(0.0, random.uniform(0, 0.008))
            voltage = 12.2 + random.uniform(-0.15, 0.15) if relay == "ON" else random.uniform(0, 0.03)
            sample = {
                "soil_percent": round(soil, 2),
                "soil_adc": int(2650 - soil * 9 + random.uniform(-5, 5)),
                "relay_command": relay,
                "pump_voltage_v": round(voltage, 3),
                "pump_current_a": round(current, 3),
                "pump_power_w": round(voltage * current, 3),
                "ina219_ok": True,
                "soil_ok": True,
                "soil_adc_dry": 3100,
                "soil_adc_wet": 1600,
                "automation_armed": True,
                "light_lux": round(550 + 300 * math.sin(phase), 2),
                "bh1750_ok": True,
            }
            self._store(sample)

    def _close_serial(self) -> None:
        with self._serial_lock:
            if self._serial_handle is not None:
                try:
                    self._serial_handle.close()
                except Exception:
                    pass
                self._serial_handle = None

    def _serial_loop(self) -> None:
        if serial is None:
            self.connection_state = "error"
            self.connection_detail = "pyserial belum terpasang."
            self.alerts.notify("pyserial_missing", "error", "pyserial belum tersedia", "Dependensi belum terpasang.", "Jalankan pip install -r requirements.txt.", force=True)
            return
        while not self._stop.is_set():
            if not self.port:
                self._stop.wait(0.5)
                continue
            try:
                self.connection_state = "menghubungkan"
                self.connection_detail = f"Membuka {self.port}…"
                with self._serial_lock:
                    self._serial_handle = serial.Serial(
                        self.port,
                        int(self.config["serial"]["baudrate"]),
                        timeout=float(self.config["serial"]["timeout_seconds"]),
                    )
                self.connection_state = "terhubung"
                self.connection_detail = f"Membaca {self.port} pada {self.config['serial']['baudrate']} baud."
                self._connected_since = time.monotonic()
                self._port_changed.clear()
                while not self._stop.is_set() and not self._port_changed.is_set():
                    with self._serial_lock:
                        handle = self._serial_handle
                    if handle is None:
                        break
                    raw = handle.readline()
                    if not raw:
                        self._check_stale()
                        continue
                    line = raw.decode("utf-8", errors="replace")
                    try:
                        sample = parse_json_line(line)
                        if sample is not None:
                            self._store(sample.as_dict())
                    except SampleParseError as exc:
                        self.alerts.notify(
                            "parse_failed", "warning", "Sampel serial JSON ditolak",
                            str(exc), "Periksa kontrak JSON Lines firmware pada PANDUAN_DATA_ESP_WEBSITE.md."
                        )
            except (OSError, serial.SerialException) as exc:
                self.connection_state = "error"
                self.connection_detail = str(exc)
                self.alerts.notify(
                    "serial_connection", "error", "ESP32 terputus / COM port tidak dapat dibuka",
                    f"Kemungkinan port tidak tersedia, akses ditolak, atau kabel terlepas: {exc}",
                    "Tutup Arduino Serial Monitor, cek kabel/port, lalu pilih COM port kembali."
                )
                self._stop.wait(float(self.config["serial"]["reconnect_seconds"]))
            finally:
                self._close_serial()

    def _check_stale(self) -> bool:
        stale_after = float(self.config["monitoring"]["stale_after_seconds"])
        reference = self.last_sample_monotonic if self.last_sample_monotonic is not None else self._connected_since
        stale = reference is not None and time.monotonic() - reference > stale_after
        if stale and not self._last_stale_event and self.connection_state == "terhubung":
            self.alerts.notify(
                "serial_stale", "error", "ESP32 terputus / data terlambat",
                f"Tidak ada sampel JSON valid selama lebih dari {stale_after:g} detik.",
                "Cek kabel USB, firmware, baud 115200, dan pastikan Serial Monitor tertutup."
            )
            self._last_stale_event = True
        return stale

    def status(self) -> dict[str, Any]:
        latest = self.db.latest_sample()
        stale = False
        if latest:
            age = max(0.0, time.time() - latest["epoch_ms"] / 1000)
            stale = age > float(self.config["monitoring"]["stale_after_seconds"])
        elif self.mode == "hardware":
            stale = True
        if self.mode == "hardware":
            stale = (self._check_stale() or stale or self.connection_state != "terhubung"
                     or self.last_sample_monotonic is None)
        live_sample = None if stale else latest
        ina_status = "belum_diketahui"
        if live_sample and live_sample.get("ina219_ok") is True:
            ina_status = "normal"
        elif live_sample and live_sample.get("ina219_ok") is False:
            ina_status = "gagal"
        return {
            "mode": self.mode,
            "connection": {
                "state": "terlambat" if stale and self.mode == "hardware" else self.connection_state,
                "detail": self.connection_detail,
                "port": self.port,
                "stale": stale,
            },
            "latest": live_sample,
            "last_received_at": latest["received_at"] if latest else None,
            "ina219_status": ina_status,
            "events": self.db.recent_events(30),
            "calibration_configured": bool(latest and latest.get("soil_adc_dry") is not None and latest.get("soil_adc_wet") is not None) or (self.config["soil_calibration"].get("adc_wet") is not None and self.config["soil_calibration"].get("adc_dry") is not None),
        }

