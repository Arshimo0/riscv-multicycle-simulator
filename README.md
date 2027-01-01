# RISC-V Multi-Cycle Simulator & Workbench (RV32IM)

A standalone **C++17** two-pass **RV32IM assembler** and **multi-cycle common-bus CPU simulator** implementing explicit RTL micro-operations (`T0`–`T7`), paired with a three-view interactive web workbench and full Docker support.

![Execute View — Live Common-Bus Datapath](docs/workbench-execute.png)

## Highlights

- **Pure C++17 Core (Zero GUI Dependencies):** Modular assembler (`core/assembler/`) and multi-cycle CPU engine (`core/simulator/`) with 64KB little-endian byte-addressable memory and 32×32-bit register file (`x0` hardwired to zero).
- **Exact `T0`–`T7` RTL Execution:** Models the common-bus hardware datapath (`PC`, `IR`, `MAR`, `GAR`, `RS1`, `RS2`, `IMM`, `SC`, and ALU `P/N/Z` flags) documented in [`docs/rtl-spec.md`](docs/rtl-spec.md).
- **RV32I + M-Extension + Pseudo-Instructions:** Supports `ADD/SUB/XOR/OR/AND/SLL/SRL/SRA/SLT/SLTU`, `MUL/MULH/DIV/REM`, `ADDI/XORI/ORI/ANDI`, `LB/LH/LW/LBU/LHU`, `SB/SH/SW`, `BEQ/BNE/BLT/BGE/BLTU/BGEU`, `LUI/AUIPC`, `JAL/JALR`, `ECALL/EBREAK`, directives (`.org`, `.align`, `.word`, `.half`, `.byte`), and pseudo-instructions (`li`, `mv`, `neg`, `nop`).
- **Three-View Web Workbench (`1: Code`, `2: Execute`, `3: Inspect`):**
  - Live interactive Common-Bus SVG highlighting active read/write/ALU/branch transfers per cycle.
  - Continuous `T0`–`T7` timeline, 32-bit IR bitfield breakdown, synchronized editor & `.mc` PC highlighting, `old → new` change diffs, dark/light themes, and full keyboard shortcuts.
- **Containerized Deployment:** Multi-stage `Dockerfile` compiles the C++17 core, runs the end-to-end test suite during build, and serves the web workbench via Gunicorn.

## Architecture

```text
riscv-multicycle-simulator/
├── core/
│   ├── assembler/      # Two-pass RV32IM assembler (.asm -> .mc & 64KB .bin)
│   └── simulator/      # Multi-cycle CPU core (T0-T7) + JSON REPL bridge
├── web/                # Flask backend & 3-view Silicon Workbench frontend
├── docs/               # Common-bus datapath diagram & RTL timing specification
├── examples/           # Sample RV32IM assembly programs
├── tests/              # End-to-end Python unittest suite for the C++ binaries
├── Dockerfile          # Multi-stage C++17 build + slim Python runtime
└── docker-compose.yml