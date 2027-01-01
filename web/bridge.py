from __future__ import annotations

import json
import os
import re
import struct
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
        self._mem_start: int = 0
        self._mem_words: int = 64
        self._shadow_words: dict[int, int] = {}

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

    @staticmethod
    def _parse_error_lines(error_text: str) -> list[dict[str, Any]]:
        errors: list[dict[str, Any]] = []
        for raw_line in error_text.splitlines():
            text = raw_line.strip()
            if not text:
                continue
            match = re.match(r"Line\s+(\d+)\s*:\s*(.*)", text)
            if match:
                errors.append({"line": int(match.group(1)), "message": match.group(2).strip()})
            elif not text.startswith("Assembly failed"):
                errors.append({"line": None, "message": text})
        return errors

    @staticmethod
    def _parse_listing(mc_path: Path, source_code: str) -> list[dict[str, Any]]:
        listing: list[dict[str, Any]] = []
        if not mc_path.exists():
            return listing

        source_lines = source_code.splitlines()
        trimmed_lines = [ln.strip() for ln in source_lines]
        search_idx = 0
        prev_line_num: int | None = None
        prev_src: str = ""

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

            line_num: int | None = None
            src_lower = src.lower()
            is_multi_entry = (
                src_lower.startswith("li ")
                or src_lower.startswith("li\t")
                or ".word" in src_lower
                or ".half" in src_lower
                or ".byte" in src_lower
            )

            if prev_line_num is not None and src == prev_src and is_multi_entry:
                line_num = prev_line_num
            else:
                for idx in range(search_idx, len(trimmed_lines)):
                    if trimmed_lines[idx] == src:
                        line_num = idx + 1
                        search_idx = idx + 1
                        break
                if line_num is None and prev_line_num is not None and src == prev_src:
                    line_num = prev_line_num

            prev_line_num = line_num
            prev_src = src

            listing.append(
                {
                    "address": addr,
                    "address_hex": parts[0],
                    "code_hex": word_hex,
                    "source": src,
                    "line": line_num,
                }
            )
        return listing

    def _load_shadow_from_bin(self, bin_path: Path) -> None:
        self._shadow_words.clear()
        if not bin_path.exists():
            return
        raw = bin_path.read_bytes()
        limit = (len(raw) // 4) * 4
        for addr in range(0, limit, 4):
            word = struct.unpack_from("<I", raw, addr)[0]
            if word != 0:
                self._shadow_words[addr] = word

    def _collect_mem_changes_locked(self, state: dict[str, Any]) -> list[dict[str, int]]:
        changes: list[dict[str, int]] = []
        seen_addrs: set[int] = set()

        mem_map = {int(cell["addr"]): int(cell["word"]) for cell in state.get("memory", [])}

        # 1. Exact write reported by the C++ core during T7
        write_addr = int(state.get("last_mem_write_addr", -1))
        if write_addr >= 0:
            aligned = write_addr & ~3
            if aligned in mem_map:
                new_word = mem_map[aligned]
            else:
                # Query exact word from C++ memory without disturbing user's active window
                probe = self._send_command_locked(f"MEM_WINDOW {aligned} 4")
                probe_map = {int(c["addr"]): int(c["word"]) for c in probe.get("memory", [])}
                new_word = probe_map.get(aligned, 0)
                self._send_command_locked(f"MEM_WINDOW {self._mem_start} {self._mem_words}")

            prev_word = self._shadow_words.get(aligned, 0)
            self._shadow_words[aligned] = new_word
            changes.append({"addr": aligned, "prev": prev_word, "value": new_word})
            seen_addrs.add(aligned)

        # 2. Detect any other changes visible in the current memory window (e.g. after Run)
        for addr, word in mem_map.items():
            if addr in seen_addrs:
                continue
            prev_word = self._shadow_words.get(addr, 0)
            if word != prev_word:
                self._shadow_words[addr] = word
                changes.append({"addr": addr, "prev": prev_word, "value": word})

        return changes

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
                    "error_lines": self._parse_error_lines(err_msg),
                    "listing": [],
                }

            self._last_source = source_code
            self._last_listing = self._parse_listing(mc_path, source_code)
            self._load_shadow_from_bin(bin_path)

            state = self._send_command_locked(f"LOAD {bin_path}")
            return {
                "ok": state.get("ok", False),
                "error": state.get("error", ""),
                "error_lines": [],
                "state": state,
                "listing": self._last_listing,
                "mem_changes": [],
            }

    def command(self, cmd: str) -> dict[str, Any]:
        with self._lock:
            state = self._send_command_locked(cmd)
            mem_changes = self._collect_mem_changes_locked(state) if state.get("ok") else []
            return {
                "ok": state.get("ok", False),
                "error": state.get("error", ""),
                "state": state,
                "listing": self._last_listing,
                "mem_changes": mem_changes,
            }

    def set_memory_window(self, start_addr: int, words: int) -> dict[str, Any]:
        with self._lock:
            self._mem_start = start_addr & ~3
            self._mem_words = words
            state = self._send_command_locked(f"MEM_WINDOW {self._mem_start} {self._mem_words}")
            mem_changes = self._collect_mem_changes_locked(state) if state.get("ok") else []
            return {
                "ok": state.get("ok", False),
                "error": state.get("error", ""),
                "state": state,
                "listing": self._last_listing,
                "mem_changes": mem_changes,
            }

    def reset(self) -> dict[str, Any]:
        with self._lock:
            bin_path = self._temp_dir / "program.bin"
            if self._last_listing and bin_path.exists():
                self._load_shadow_from_bin(bin_path)
                state = self._send_command_locked(f"LOAD {bin_path}")
            else:
                self._last_listing = []
                self._shadow_words.clear()
                state = self._send_command_locked("RESET")
            return {
                "ok": state.get("ok", False),
                "error": state.get("error", ""),
                "state": state,
                "listing": self._last_listing,
                "mem_changes": [],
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