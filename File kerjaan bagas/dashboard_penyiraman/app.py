import argparse
from pathlib import Path

from dashboard.web import create_app


def parse_args():
    parser = argparse.ArgumentParser(description="Dashboard lokal penyiraman ESP32")
    parser.add_argument("--mode", choices=["demo", "hardware"], default="demo")
    parser.add_argument("--port", help="COM port awal, misalnya COM5")
    parser.add_argument("--host", default="127.0.0.1", help="Tetap gunakan 127.0.0.1 untuk akses lokal")
    parser.add_argument("--port-web", type=int, default=5000, help="Port HTTP lokal")
    return parser.parse_args()


if __name__ == "__main__":
    args = parse_args()
    if args.host != "127.0.0.1":
        raise SystemExit("Demi keamanan lokal, --host hanya boleh 127.0.0.1")
    base_dir = Path(__file__).resolve().parent
    app = create_app(base_dir, mode=args.mode, port=args.port)
    print(f"Dashboard {args.mode.upper()} tersedia di http://127.0.0.1:{args.port_web}")
    app.run(host="127.0.0.1", port=args.port_web, debug=False, use_reloader=False, threaded=True)

