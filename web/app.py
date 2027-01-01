from __future__ import annotations

import atexit
from flask import Flask, jsonify, render_template, request

from bridge import SimulatorBridge

app = Flask(__name__)
bridge = SimulatorBridge()
atexit.register(bridge.close)


@app.route("/")
def index():
    return render_template("index.html")


@app.route("/api/state", methods=["GET"])
def api_state():
    try:
        return jsonify(bridge.command("STATE"))
    except Exception as exc:
        return jsonify({"ok": False, "error": str(exc)}), 500


@app.route("/api/assemble", methods=["POST"])
def api_assemble():
    payload = request.get_json(silent=True) or {}
    source = payload.get("source", "")
    if not isinstance(source, str) or not source.strip():
        return jsonify({"ok": False, "error": "Assembly source code cannot be empty."}), 400
    try:
        result = bridge.assemble_and_load(source)
        status = 200 if result.get("ok") else 400
        return jsonify(result), status
    except Exception as exc:
        return jsonify({"ok": False, "error": str(exc)}), 500


@app.route("/api/step-cycle", methods=["POST"])
def api_step_cycle():
    try:
        return jsonify(bridge.command("STEP_CYCLE"))
    except Exception as exc:
        return jsonify({"ok": False, "error": str(exc)}), 500


@app.route("/api/step-inst", methods=["POST"])
def api_step_inst():
    try:
        return jsonify(bridge.command("STEP_INST"))
    except Exception as exc:
        return jsonify({"ok": False, "error": str(exc)}), 500


@app.route("/api/run", methods=["POST"])
def api_run():
    payload = request.get_json(silent=True) or {}
    max_cycles = int(payload.get("max_cycles", 100000))
    max_cycles = max(1, min(max_cycles, 500000))
    try:
        return jsonify(bridge.command(f"RUN {max_cycles}"))
    except Exception as exc:
        return jsonify({"ok": False, "error": str(exc)}), 500


@app.route("/api/reset", methods=["POST"])
def api_reset():
    try:
        return jsonify(bridge.command("RESET"))
    except Exception as exc:
        return jsonify({"ok": False, "error": str(exc)}), 500


@app.route("/api/memory-window", methods=["POST"])
def api_memory_window():
    payload = request.get_json(silent=True) or {}
    raw_start = str(payload.get("start", "0")).strip()
    words = int(payload.get("words", 64))
    words = max(4, min(words, 256))
    try:
        start_addr = int(raw_start, 0)
        if start_addr < 0 or start_addr >= 65536:
            return jsonify({"ok": False, "error": "Start address must be within 0x0000–0xFFFC."}), 400
        return jsonify(bridge.command(f"MEM_WINDOW {start_addr} {words}"))
    except ValueError:
        return jsonify({"ok": False, "error": f"Invalid address format: '{raw_start}'"}), 400
    except Exception as exc:
        return jsonify({"ok": False, "error": str(exc)}), 500


if __name__ == "__main__":
    print("RISC-V Multi-Cycle Simulator UI running at http://127.0.0.1:5000")
    app.run(host="127.0.0.1", port=5000, debug=True, use_reloader=False)