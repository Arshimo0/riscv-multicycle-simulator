import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT_DIR = Path(__file__).resolve().parent.parent
BUILD_DIR = ROOT_DIR / "build"
EXAMPLES_DIR = ROOT_DIR / "examples"


def exe_path(name: str) -> Path:
    suffix = ".exe" if os.name == "nt" else ""
    return BUILD_DIR / f"{name}{suffix}"


def assemble_source(source: str, tmp_dir: Path) -> tuple[subprocess.CompletedProcess, Path, Path]:
    asm_path = tmp_dir / "prog.asm"
    bin_path = tmp_dir / "prog.bin"
    mc_path = tmp_dir / "prog.mc"
    asm_path.write_text(source, encoding="utf-8")
    proc = subprocess.run(
        [str(exe_path("riscv-asm")), str(asm_path), str(bin_path), str(mc_path)],
        capture_output=True,
        text=True,
        check=False,
    )
    return proc, bin_path, mc_path


def run_repl(commands: list[str]) -> list[dict]:
    proc = subprocess.Popen(
        [str(exe_path("riscv-sim")), "--repl"],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    stdout, stderr = proc.communicate("\n".join(commands + ["QUIT"]) + "\n", timeout=10)
    if proc.returncode != 0:
        raise RuntimeError(f"Simulator exited with {proc.returncode}: {stderr}")
    return [json.loads(line) for line in stdout.splitlines() if line.strip()]


class TestRiscVEndToEnd(unittest.TestCase):
    def setUp(self) -> None:
        self.assertTrue(exe_path("riscv-asm").exists(), "Build riscv-asm before running tests.")
        self.assertTrue(exe_path("riscv-sim").exists(), "Build riscv-sim before running tests.")
        self._tmp = tempfile.TemporaryDirectory()
        self.tmp_dir = Path(self._tmp.name)

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def test_fibonacci_store_load_and_mul(self) -> None:
        src = (EXAMPLES_DIR / "fibonacci.asm").read_text(encoding="utf-8")
        proc, bin_path, _ = assemble_source(src, self.tmp_dir)
        self.assertEqual(proc.returncode, 0, proc.stderr)

        states = run_repl([f"LOAD {bin_path}", "RUN 10000", "MEM_WINDOW 256 4"])
        final = states[-1]
        self.assertTrue(final["halted"])
        self.assertEqual(final["registers"][1], 13)
        self.assertEqual(final["registers"][2], 21)
        self.assertEqual(final["registers"][5], 13)
        self.assertEqual(final["registers"][7], 39)
        mem = {cell["addr"]: cell["word"] for cell in final["memory"]}
        self.assertEqual(mem[0x0100], 13)

    def test_array_sum_with_org_data(self) -> None:
        src = (EXAMPLES_DIR / "array_sum.asm").read_text(encoding="utf-8")
        proc, bin_path, _ = assemble_source(src, self.tmp_dir)
        self.assertEqual(proc.returncode, 0, proc.stderr)

        states = run_repl([f"LOAD {bin_path}", "RUN 10000", "MEM_WINDOW 256 8"])
        final = states[-1]
        self.assertTrue(final["halted"])
        self.assertEqual(final["registers"][10], 100)  # a0
        mem = {cell["addr"]: cell["word"] for cell in final["memory"]}
        self.assertEqual(mem[0x0110], 100)

    def test_m_extension_operations(self) -> None:
        src = (EXAMPLES_DIR / "m_extension.asm").read_text(encoding="utf-8")
        proc, bin_path, _ = assemble_source(src, self.tmp_dir)
        self.assertEqual(proc.returncode, 0, proc.stderr)

        states = run_repl([f"LOAD {bin_path}", "RUN 10000"])
        final = states[-1]
        self.assertTrue(final["halted"])
        self.assertEqual(final["registers"][3], 0x2A05F200)
        self.assertEqual(final["registers"][4], 1)
        self.assertEqual(final["registers"][7], 9)
        self.assertEqual(final["registers"][8], 2)

    def test_shifts_slt_and_jal_jalr(self) -> None:
        src = (EXAMPLES_DIR / "branches_and_calls.asm").read_text(encoding="utf-8")
        proc, bin_path, _ = assemble_source(src, self.tmp_dir)
        self.assertEqual(proc.returncode, 0, proc.stderr)

        states = run_repl([f"LOAD {bin_path}", "RUN 10000"])
        final = states[-1]
        self.assertTrue(final["halted"])
        self.assertEqual(final["registers"][5], 0xFFFFFFFC)  # t0 = -4
        self.assertEqual(final["registers"][6], 0x3FFFFFFC)  # t1 logical shift
        self.assertEqual(final["registers"][7], 1)           # t2 = (-16 < 2)
        self.assertEqual(final["registers"][12], 8)          # a2 = 2 << 2

    def test_li_32bit_sign_extension(self) -> None:
        src = "\n".join([
            "li x1, 0x12345800",
            "li x2, -3000",
            "li x3, 4096",
            "ebreak",
        ])
        proc, bin_path, _ = assemble_source(src, self.tmp_dir)
        self.assertEqual(proc.returncode, 0, proc.stderr)

        states = run_repl([f"LOAD {bin_path}", "RUN 1000"])
        final = states[-1]
        self.assertEqual(final["registers"][1], 0x12345800)
        self.assertEqual(final["registers"][2], (-3000) & 0xFFFFFFFF)
        self.assertEqual(final["registers"][3], 4096)

    def test_multicycle_t0_to_t5_timing_for_addi(self) -> None:
        src = "addi x1, x0, 42\nebreak\n"
        proc, bin_path, _ = assemble_source(src, self.tmp_dir)
        self.assertEqual(proc.returncode, 0, proc.stderr)

        # ADDI takes exactly 6 clock cycles (T0, T1, T2, T3, T4, T5)
        states = run_repl([f"LOAD {bin_path}"] + ["STEP_CYCLE"] * 6)
        self.assertEqual([s["sc"] for s in states[1:]], [1, 2, 3, 4, 5, 0])
        self.assertEqual(states[-1]["registers"][1], 42)
        self.assertEqual(states[-1]["instructions"], 1)

    def test_assembler_reports_invalid_register_with_line_number(self) -> None:
        proc, _, _ = assemble_source("addi x1, x0, 1\nadd x2, x1, BADREG\n", self.tmp_dir)
        self.assertNotEqual(proc.returncode, 0)
        self.assertIn("Line 2", proc.stderr)


if __name__ == "__main__":
    unittest.main(verbosity=2)