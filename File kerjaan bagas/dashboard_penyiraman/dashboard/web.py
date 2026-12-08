import json
import time
from pathlib import Path
from typing import Any

from flask import Flask, Response, jsonify, render_template, request

from .database import Database
from .runtime import Runtime, now_stamp


RANGE_SECONDS = {"15m": 15 * 60, "1h": 60 * 60, "24h": 24 * 60 * 60}
WEATHER_OPTIONS = {"cerah", "mendung", "hujan", "tidak dicatat"}


def load_config(path: Path) -> dict[str, Any]:
    with path.open("r", encoding="utf-8") as handle:
        return json.load(handle)


def create_app(base_dir: Path, mode: str = "demo", port: str | None = None, start_runtime: bool = True) -> Flask:
    config = load_config(base_dir / "config.json")
    db_key = "demo_database" if mode == "demo" else "hardware_database"
    database = Database(base_dir / config["storage"][db_key])
    runtime = Runtime(mode, config, database, port)

    app = Flask(
        __name__,
        template_folder=str(base_dir / "templates"),
        static_folder=str(base_dir / "static"),
    )
    app.config.update(DASHBOARD_CONFIG=config, DASHBOARD_RUNTIME=runtime, DASHBOARD_DB=database)

    @app.get("/")
    def index():
        return render_template("index.html", mode=mode)

    @app.get("/api/status")
    def api_status():
        return jsonify(runtime.status())

    @app.get("/api/history")
    def api_history():
        selected_range = request.args.get("range", "15m")
        seconds = RANGE_SECONDS.get(selected_range)
        if seconds is None:
            return jsonify({"error": "Rentang harus 15m, 1h, atau 24h"}), 400
        end = int(time.time() * 1000)
        since = end - seconds * 1000
        if "start_ms" in request.args or "end_ms" in request.args:
            since = request.args.get("start_ms", type=int)
            end = request.args.get("end_ms", type=int)
            if (since is None or end is None or since < 0 or end > 2**63 - 1
                    or not 0 < end - since <= seconds * 1000):
                return jsonify({"error": "Interval zoom tidak valid"}), 400
        limit = int(config["storage"]["max_history_points"])
        max_gap_ms = round(config["monitoring"]["stale_after_seconds"] * 1000)
        return jsonify({"range": selected_range, "start_ms": since, "end_ms": end,
                        "samples": database.history(since, limit, end),
                        **database.interval_analysis(since, end, max_gap_ms)})

    @app.get("/api/ports")
    def api_ports():
        return jsonify({"ports": runtime.available_ports(), "selected": runtime.port})

    @app.post("/api/serial/connect")
    def api_serial_connect():
        body = request.get_json(silent=True) or {}
        port_name = body.get("port")
        if not isinstance(port_name, str) or not port_name.strip():
            return jsonify({"error": "Pilih COM port yang valid"}), 400
        try:
            runtime.select_port(port_name.strip())
        except ValueError as exc:
            return jsonify({"error": str(exc)}), 400
        return jsonify({"ok": True, "port": runtime.port})

    @app.post("/api/weather")
    def api_weather():
        body = request.get_json(silent=True) or {}
        condition = str(body.get("condition", "")).strip().lower()
        note = str(body.get("note", "")).strip()[:200]
        if condition not in WEATHER_OPTIONS:
            return jsonify({"error": "Pilihan cuaca tidak valid"}), 400
        stamp, epoch = now_stamp()
        database.insert_weather(stamp, epoch, condition, note)
        database.insert_event(
            stamp, epoch, "info", "weather_manual",
            f"Cuaca manual ditandai: {condition}",
            "Input pengguna, bukan pembacaan sensor.",
            "Gunakan penanda ini sebagai konteks saat meninjau atau mengekspor data."
        )
        return jsonify({"ok": True, "occurred_at": stamp})

    @app.get("/api/export.csv")
    def api_export():
        content = database.export_csv()
        filename = "simulasi_demo.csv" if mode == "demo" else "data_eksperimen.csv"
        return Response(
            "\ufeff" + content,
            mimetype="text/csv; charset=utf-8",
            headers={"Content-Disposition": f'attachment; filename="{filename}"'},
        )

    @app.get("/api/health")
    def health():
        return jsonify({"ok": True, "mode": mode})

    if start_runtime:
        runtime.start()
    return app

