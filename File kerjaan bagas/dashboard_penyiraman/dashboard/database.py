import csv
import io
import sqlite3
from contextlib import closing
from pathlib import Path
from typing import Any, Iterable


CHART_METRICS = ("soil_percent", "light_lux", "pump_voltage_v", "pump_current_a", "pump_power_w")
MARKER_LIMIT = 300


class Database:
    def __init__(self, path: Path):
        self.path = path
        path.parent.mkdir(parents=True, exist_ok=True)
        self._initialize()

    def connect(self) -> sqlite3.Connection:
        connection = sqlite3.connect(self.path, timeout=10)
        connection.row_factory = sqlite3.Row
        return connection

    def _initialize(self) -> None:
        with closing(self.connect()) as db, db:
            db.executescript(
                """
                PRAGMA journal_mode=WAL;
                CREATE TABLE IF NOT EXISTS samples (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    received_at TEXT NOT NULL,
                    epoch_ms INTEGER NOT NULL,
                    source TEXT NOT NULL CHECK(source IN ('hardware', 'demo')),
                    soil_percent REAL,
                    soil_adc INTEGER,
                    relay_command TEXT,
                    pump_voltage_v REAL,
                    pump_current_a REAL,
                    pump_power_w REAL,
                    ina219_ok INTEGER,
                    soil_ok INTEGER,
                    soil_adc_dry INTEGER,
                    soil_adc_wet INTEGER,
                    automation_armed INTEGER
                );
                CREATE INDEX IF NOT EXISTS idx_samples_epoch ON samples(epoch_ms);
                CREATE TABLE IF NOT EXISTS events (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    occurred_at TEXT NOT NULL,
                    epoch_ms INTEGER NOT NULL,
                    level TEXT NOT NULL,
                    code TEXT NOT NULL,
                    message TEXT NOT NULL,
                    cause TEXT NOT NULL,
                    action TEXT NOT NULL
                );
                CREATE INDEX IF NOT EXISTS idx_events_epoch ON events(epoch_ms);
                CREATE TABLE IF NOT EXISTS weather_markers (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    occurred_at TEXT NOT NULL,
                    epoch_ms INTEGER NOT NULL,
                    condition TEXT NOT NULL,
                    note TEXT NOT NULL DEFAULT ''
                );
                """
            )
            columns = {row[1] for row in db.execute("PRAGMA table_info(samples)").fetchall()}
            for name, kind in (
                ("soil_adc_dry", "INTEGER"), ("soil_adc_wet", "INTEGER"), ("automation_armed", "INTEGER"),
                ("light_lux", "REAL"), ("bh1750_ok", "INTEGER"), ("relay2_on", "INTEGER")
            ):
                if name not in columns:
                    db.execute(f"ALTER TABLE samples ADD COLUMN {name} {kind}")

    def insert_sample(self, received_at: str, epoch_ms: int, source: str, sample: dict[str, Any]) -> int:
        fields = [
            "soil_percent", "soil_adc", "relay_command", "pump_voltage_v",
            "pump_current_a", "pump_power_w", "ina219_ok", "soil_ok",
            "soil_adc_dry", "soil_adc_wet", "automation_armed", "light_lux", "bh1750_ok", "relay2_on"
        ]
        values = [sample.get(field) for field in fields]
        with closing(self.connect()) as db, db:
            cursor = db.execute(
                f"INSERT INTO samples (received_at, epoch_ms, source, {', '.join(fields)}) "
                f"VALUES (?, ?, ?, {', '.join('?' for _ in fields)})",
                [received_at, epoch_ms, source, *values],
            )
            return int(cursor.lastrowid)

    def latest_sample(self) -> dict[str, Any] | None:
        with closing(self.connect()) as db, db:
            row = db.execute("SELECT * FROM samples ORDER BY epoch_ms DESC, id DESC LIMIT 1").fetchone()
        if row is None:
            return None
        sample = dict(row)
        for key in ("soil_ok", "ina219_ok", "bh1750_ok", "automation_armed", "relay2_on"):
            if sample[key] is not None:
                sample[key] = bool(sample[key])
        return sample

    def history(self, since_epoch_ms: int, limit: int, until_epoch_ms: int = 2**63 - 1) -> list[dict[str, Any]]:
        with closing(self.connect()) as db, db:
            rows = db.execute(
                """
                WITH ordered AS (
                    SELECT *,
                           ROW_NUMBER() OVER (ORDER BY epoch_ms, id) AS sample_no,
                           COUNT(*) OVER () AS total_samples
                    FROM samples WHERE epoch_ms BETWEEN ? AND ?
                )
                , selected AS (
                    SELECT * FROM ordered
                    WHERE total_samples <= ?
                       OR sample_no = total_samples
                       OR sample_no % MAX(1, CAST((total_samples + ? - 1) / ? AS INTEGER)) = 1
                    ORDER BY epoch_ms DESC, id DESC
                    LIMIT ?
                )
                SELECT * FROM selected ORDER BY epoch_ms, id
                """,
                (since_epoch_ms, until_epoch_ms, limit, limit, limit, limit),
            ).fetchall()
        return [dict(row) for row in rows]

    def interval_analysis(self, start: int, end: int, max_gap_ms: int) -> dict:
        operations = ("min", "avg", "max", "count")
        aggregates = ", ".join(f"{op}({field}) AS {field}_{op}"
                               for field in CHART_METRICS for op in operations)
        with closing(self.connect()) as db, db:
            db.execute("BEGIN")
            values = db.execute(f"SELECT {aggregates} FROM samples WHERE epoch_ms BETWEEN ? AND ?",
                                (start, end)).fetchone()
            changes = db.execute("""
                WITH previous_sample AS (
                    SELECT epoch_ms, id, relay_command FROM samples WHERE epoch_ms < ?
                    ORDER BY epoch_ms DESC, id DESC LIMIT 1
                ), observations AS (
                    SELECT * FROM previous_sample
                    UNION ALL
                    SELECT epoch_ms, id, relay_command FROM samples WHERE epoch_ms BETWEEN ? AND ?
                ), compared AS (
                    SELECT *, LAG(relay_command) OVER timeline AS previous_command,
                           LAG(epoch_ms) OVER timeline AS previous_ms
                    FROM observations WINDOW timeline AS (ORDER BY epoch_ms, id)
                )
                SELECT epoch_ms, relay_command, COUNT(*) OVER () AS total
                FROM compared WHERE previous_command IN ('ON','OFF')
                    AND relay_command IN ('ON','OFF') AND relay_command != previous_command
                    AND epoch_ms - previous_ms <= ?
                ORDER BY epoch_ms DESC, id DESC LIMIT ?
            """, (start, start, end, max_gap_ms, MARKER_LIMIT)).fetchall()
        return {
            "statistics": {field: {op: values[f"{field}_{op}"] for op in operations}
                           for field in CHART_METRICS},
            "relay_changes": [{"epoch_ms": r["epoch_ms"], "command": r["relay_command"]}
                              for r in reversed(changes)],
            "relay_change_count": changes[0]["total"] if changes else 0,
        }

    def insert_event(self, occurred_at: str, epoch_ms: int, level: str, code: str, message: str, cause: str, action: str) -> None:
        with closing(self.connect()) as db, db:
            db.execute(
                "INSERT INTO events (occurred_at, epoch_ms, level, code, message, cause, action) VALUES (?, ?, ?, ?, ?, ?, ?)",
                (occurred_at, epoch_ms, level, code, message, cause, action),
            )

    def recent_events(self, limit: int = 30) -> list[dict[str, Any]]:
        with closing(self.connect()) as db, db:
            rows = db.execute("SELECT * FROM events ORDER BY epoch_ms DESC, id DESC LIMIT ?", (limit,)).fetchall()
        return [dict(row) for row in rows]

    def insert_weather(self, occurred_at: str, epoch_ms: int, condition: str, note: str) -> None:
        with closing(self.connect()) as db, db:
            db.execute(
                "INSERT INTO weather_markers (occurred_at, epoch_ms, condition, note) VALUES (?, ?, ?, ?)",
                (occurred_at, epoch_ms, condition, note),
            )

    def export_csv(self) -> str:
        output = io.StringIO(newline="")
        writer = csv.writer(output)
        writer.writerow([
            "waktu_laptop_asia_jakarta", "sumber", "kelembapan_persen", "adc_mentah",
            "perintah_relay", "tegangan_pompa_v", "arus_pompa_a", "daya_pompa_w",
            "ina219_ok", "soil_ok", "cuaca_manual", "catatan_cuaca", "light_lux", "bh1750_ok", "relay2_on"
        ])
        with closing(self.connect()) as db, db:
            rows = db.execute(
                """
                SELECT s.*,
                       (SELECT condition FROM weather_markers w WHERE w.epoch_ms <= s.epoch_ms ORDER BY w.epoch_ms DESC LIMIT 1) AS weather,
                       (SELECT note FROM weather_markers w WHERE w.epoch_ms <= s.epoch_ms ORDER BY w.epoch_ms DESC LIMIT 1) AS weather_note
                FROM samples s ORDER BY s.epoch_ms ASC
                """
            ).fetchall()
        for row in rows:
            writer.writerow([
                row["received_at"], row["source"], row["soil_percent"], row["soil_adc"],
                row["relay_command"], row["pump_voltage_v"], row["pump_current_a"],
                row["pump_power_w"], row["ina219_ok"], row["soil_ok"], row["weather"], row["weather_note"],
                row["light_lux"], row["bh1750_ok"], row["relay2_on"]
            ])
        return output.getvalue()

