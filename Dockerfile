# Stage 1: Compile the C++17 assembler and multi-cycle simulator
FROM gcc:13-bookworm AS builder

WORKDIR /src
COPY core/ ./core/

RUN mkdir -p /src/build && \
    g++ -std=c++17 -O2 -Wall -Wextra \
        core/assembler/utils.cpp \
        core/assembler/pseudo.cpp \
        core/assembler/assembler.cpp \
        core/assembler/main.cpp \
        -o /src/build/riscv-asm && \
    g++ -std=c++17 -O2 -Wall -Wextra \
        core/simulator/memory.cpp \
        core/simulator/register_file.cpp \
        core/simulator/simulator.cpp \
        core/simulator/main.cpp \
        -o /src/build/riscv-sim

# Stage 2: Lightweight Python web workbench runtime
FROM python:3.12-slim AS runtime

ENV PYTHONDONTWRITEBYTECODE=1 \
    PYTHONUNBUFFERED=1 \
    PORT=5000

WORKDIR /app

COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt gunicorn

COPY --from=builder /src/build/riscv-asm /app/build/riscv-asm
COPY --from=builder /src/build/riscv-sim /app/build/riscv-sim
COPY web/ ./web/
COPY examples/ ./examples/
COPY tests/ ./tests/

# Verify compiled C++ binaries inside the container image at build time
RUN python -m unittest discover -s tests -v

EXPOSE 5000

# Single worker + threads keeps the stateful C++ REPL bridge consistent across requests
CMD ["gunicorn", "--chdir", "/app/web", "--workers", "1", "--threads", "4", "--bind", "0.0.0.0:5000", "app:app"]