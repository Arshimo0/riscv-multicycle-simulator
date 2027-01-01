from __future__ import annotations

import json
import os
import subprocess
import tempfile
import threading
from pathlib import Path
from typing import Any


ROOT_DIR = Path(__file__).resolve().parent.parent
BUILD_DIR = ROOT_DIR / "build"


def _exe_name(base: str) -> str:
    return f"{base}.exe" if os.name == "nt" else base


class SimulatorBridge:
    """Thread-safe bridge between Flask and the C++17 assembler/simulator binaries."""

    def __init__(self) -> None:
        self.asm_bin = BUILD_DIR / _exe_name("riscv-asm")
        self.sim_bin = BUILD_DIR / _exe_name("riscv-sim")
        self._lock = threading.Lock()
        self._proc: subprocess.Popen[str] | None = None
        self._temp_dir = Path(tempfile.mkdtemp(prefix="riscv_web_"))
        self._last_listing: list[dict[str, Any]] = []
        self._last_source: str = ""

    def ensure_binaries(self) -> None:
        missing = [str(p) for p in (self.asm_bin, self.sim_bin) if not p.exists()]
        if missing:
            raise FileNotFoundError(
                "Compiled C++ binaries not found: "
                + ", ".join(missing)
                + ". Build core/assembler and core/simulator into build/ first."
            )

    def _start_sim_locked(self) -> None:
        self.ensure_binaries()
        if self._proc is not None and self._proc.poll() is None:
            return
        self._proc = subprocess.Popen(
            [str(self.sim_bin), "--repl"],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            bufsize=1,
        )

    def _send_command_locked(self, command: str) -> dict[str, Any]:
        self._start_sim_locked()
        assert self._proc is not None
        assert self._proc.stdin is not None
        assert self._proc.stdout is not None

        self._proc.stdin.write(command + "\n")
        self._proc.stdin.flush()
        raw_line = self._proc.stdout.readline()
        if not raw_line:
            stderr_out = self._proc.stderr.read() if self._proc.stderr else ""
            self._proc = None
            raise RuntimeError(f"Simulator process terminated unexpectedly. {stderr_out}".strip())
        return json.loads(raw_line)

    def _parse_listing(self, mc_path: Path) -> list[dict[str, Any]]:
        listing: list[dict[str, Any]] = []
        if not mc_path.exists():
            return listing
        for line in mc_path.read_text(encoding="utf-8").splitlines():
            line = line.strip()
            if not line or not line.startswith("0x"):
                continue
            parts = line.split(None, 2)
            if len(parts) < 2:
                continue
            addr = int(parts[0], 16)
            word_hex = parts[1]
            src = parts[2].strip() if len(parts) > 2 else ""
            listing.append(
                {
                    "address": addr,
                    "address_hex": parts[0],
                    "code_hex": word_hex,
                    "source": src,
                }
            )
        return listing

    def assemble_and_load(self, source_code: str) -> dict[str, Any]:
        with self._lock:
            self.ensure_binaries()
            asm_path = self._temp_dir / "program.asm"
            bin_path = self._temp_dir / "program.bin"
            mc_path = self._temp_dir / "program.mc"

            asm_path.write_text(source_code, encoding="utf-8")
            proc = subprocess.run(
                [str(self.asm_bin), str(asm_path), str(bin_path), str(mc_path)],
                capture_output=True,
                text=True,
                check=False,
            )

            if proc.returncode != 0:
                err_msg = (proc.stderr or proc.stdout).strip() or "Assembly failed."
                return {
                    "ok": False,
                    "error": err_msg,
                    "listing": [],
                }

            self._last_source = source_code
            self._last_listing = self._parse_listing(mc_path)
            state = self._send_command_locked(f"LOAD {bin_path}")
            return {
                "ok": state.get("ok", False),
                "error": state.get("error", ""),
                "state": state,
                "listing": self._last_listing,
            }

    def command(self, cmd: str) -> dict[str, Any]:
        with self._lock:
            state = self._send_command_locked(cmd)
            return {
                "ok": state.get("ok", False),
                "error": state.get("error", ""),
                "state": state,
                "listing": self._last_listing,
            }

    def close(self) -> None:
        with self._lock:
            if self._proc is not None and self._proc.poll() is None:
                try:
                    if self._proc.stdin:
                        self._proc.stdin.write("QUIT\n")
                        self._proc.stdin.flush()
                    self._proc.wait(timeout=2)
                except Exception:
                    self._proc.kill()
            self._proc = None