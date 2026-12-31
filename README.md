# RISC-V Multi-Cycle Simulator (RV32IM)

A two-pass RV32IM assembler and multi-cycle common-bus CPU simulator built in standard C++17, paired with a lightweight web interface for cycle-by-cycle (`T0`–`T7`) inspection.

## Planned Architecture

- **`docs/`** — Common-bus datapath diagram and RTL micro-operation timing specifications.
- **`core/assembler/`** — Standalone C++17 RV32IM assembler (`.asm` → `.mc` & 64KB `.bin`).
- **`core/simulator/`** — Multi-cycle CPU core (`Memory`, `RegisterFile`, `PC`, `IR`, `MAR`, `GAR`, `SC`, `P/N/Z` flags).
- **`web/`** — Python backend bridge and interactive web dashboard.
- **`examples/` & `tests/`** — Sample RISC-V assembly programs and automated tests.

## Status

🚧 Work in progress — currently setting up architecture documentation and core modules.