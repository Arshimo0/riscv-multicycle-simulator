const ABI_NAMES = [
    "zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2",
    "s0/fp", "s1", "a0", "a1", "a2", "a3", "a4", "a5",
    "a6", "a7", "s2", "s3", "s4", "s5", "s6", "s7",
    "s8", "s9", "s10", "s11", "t3", "t4", "t5", "t6"
];

const SAMPLES = {
    fibonacci: `# Fibonacci(7) = 13, Store/Load, and M-Extension MUL
    addi x1, x0, 0      # a = 0
    addi x2, x0, 1      # b = 1
    addi x3, x0, 7      # counter = 7
fib:
    add  x4, x1, x2     # next = a + b
    mv   x1, x2
    mv   x2, x4
    addi x3, x3, -1
    bne  x3, x0, fib
    sw   x1, 256(x0)    # M[0x0100] = 13
    lw   x5, 256(x0)    # x5 = 13
    addi x6, x0, 3
    mul  x7, x5, x6     # x7 = 39
    ebreak`,

    array_sum: `# Sum 4 integers stored at 0x0100 and store result at 0x0110
    li   t0, 0x0100     # base pointer
    addi t1, zero, 4    # length = 4
    addi a0, zero, 0    # accumulator = 0
loop:
    lw   t2, 0(t0)
    add  a0, a0, t2
    addi t0, t0, 4
    addi t1, t1, -1
    bne  t1, zero, loop
    sw   a0, 0(t0)      # store sum (100) at 0x0110
    ebreak

.org 0x0100
    .word 10, 20, 30, 40`,

    m_ext: `# M-Extension Arithmetic (MUL, MULH, DIV, REM)
    li   x1, 100000
    li   x2, 50000
    mul  x3, x1, x2     # low 32 bits of 5,000,000,000
    mulh x4, x1, x2     # high 32 bits (1)
    addi x5, x0, 47
    addi x6, x0, 5
    div  x7, x5, x6     # 9
    rem  x8, x5, x6     # 2
    ebreak`,

    branches: `# Shifts, Signed Comparisons (SLT), and Function Call (JAL/JALR)
    addi a0, zero, -16
    addi a1, zero, 2
    sra  t0, a0, a1     # arithmetic right shift -> -4
    srl  t1, a0, a1     # logical right shift
    slt  t2, a0, a1     # -16 < 2 -> 1
    jal  ra, double_val
    ebreak
double_val:
    sll  a2, a1, a1     # 2 << 2 = 8
    jalr zero, ra, 0`
};

// Application State
let activeView = "code";
let lastState = null;
let prevState = null;
let prevRegisters = new Array(32).fill(0);
let lastListing = [];
let traceLog = [];
let errorLineSet = new Set();
let activeEditorLine = null;
let regChangeHistory = new Map(); // idx -> { idx, prev, value, cycle }
let memChangeHistory = new Map(); // addr -> { addr, prev, value, cycle }
let playTimer = null;

// DOM References
const editor = document.getElementById("asm-editor");
const gutter = document.getElementById("editor-gutter");
const editorHighlights = document.getElementById("editor-highlights");
const sampleSelect = document.getElementById("sample-select");
const feedbackBox = document.getElementById("asm-feedback");
const feedbackHead = document.getElementById("asm-feedback-head");
const errorListEl = document.getElementById("asm-error-list");
const shortcutsModal = document.getElementById("shortcuts-modal");

// =====================================================================
// Formatting Helpers
// =====================================================================
function hex32(val) {
    return "0x" + ((val >>> 0).toString(16).toUpperCase().padStart(8, "0"));
}

function hexN(val, digits) {
    return "0x" + ((val >>> 0).toString(16).toUpperCase().padStart(digits, "0"));
}

function binPad(val, bits) {
    return ((val >>> 0) & ((1 << bits) - 1)).toString(2).padStart(bits, "0");
}

function bin32Grouped(val) {
    const b = (val >>> 0).toString(2).padStart(32, "0");
    return `${b.slice(0, 8)} ${b.slice(8, 16)} ${b.slice(16, 24)} ${b.slice(24, 32)}`;
}

function leBytes(word) {
    const u = word >>> 0;
    return [u & 0xff, (u >>> 8) & 0xff, (u >>> 16) & 0xff, (u >>> 24) & 0xff]
        .map(x => x.toString(16).toUpperCase().padStart(2, "0"))
        .join(" ");
}

function escapeHtml(str) {
    return String(str)
        .replaceAll("&", "&amp;")
        .replaceAll("<", "&lt;")
        .replaceAll(">", "&gt;");
}

// =====================================================================
// Theme & View Navigation
// =====================================================================
function applyTheme(theme) {
    document.documentElement.setAttribute("data-theme", theme);
    localStorage.setItem("riscv-workbench-theme", theme);
    document.getElementById("icon-theme-sun").classList.toggle("hidden", theme === "light");
    document.getElementById("icon-theme-moon").classList.toggle("hidden", theme === "dark");
}

function toggleTheme() {
    const cur = document.documentElement.getAttribute("data-theme") || "dark";
    applyTheme(cur === "dark" ? "light" : "dark");
}

function switchView(viewName) {
    activeView = viewName;
    document.querySelectorAll(".view").forEach(v => {
        v.classList.toggle("active", v.id === `view-${viewName}`);
    });
    document.querySelectorAll(".view-tab").forEach(btn => {
        const isAct = btn.dataset.view === viewName;
        btn.classList.toggle("active", isAct);
        btn.setAttribute("aria-selected", isAct ? "true" : "false");
    });
    if (viewName === "code") {
        renderEditorDecorations();
    }
}

// =====================================================================
// Editor Line Numbers, Active PC Highlight & Error Highlights
// =====================================================================
function renderEditorDecorations() {
    const lineCount = Math.max(1, editor.value.split("\n").length);
    const lh = 21;
    const padTop = 12;

    let gutterHtml = "";
    for (let i = 1; i <= lineCount; i++) {
        const isErr = errorLineSet.has(i);
        const isAct = !isErr && activeEditorLine === i;
        const cls = isErr ? "gutter-line is-error" : (isAct ? "gutter-line is-active" : "gutter-line");
        const mark = isErr ? "✕" : (isAct ? "▶" : "");
        gutterHtml += `<div class="${cls}"><span class="gutter-marker">${mark}</span><span>${i}</span></div>`;
    }
    gutter.innerHTML = gutterHtml;
    gutter.scrollTop = editor.scrollTop;

    let hlHtml = "";
    const scrollTop = editor.scrollTop;
    errorLineSet.forEach(ln => {
        if (ln >= 1 && ln <= lineCount) {
            const top = padTop + (ln - 1) * lh - scrollTop;
            hlHtml += `<div class="editor-hl-bar hl-err" style="top:${top}px"></div>`;
        }
    });
    if (activeEditorLine !== null && !errorLineSet.has(activeEditorLine) && activeEditorLine <= lineCount) {
        const top = padTop + (activeEditorLine - 1) * lh - scrollTop;
        hlHtml += `<div class="editor-hl-bar hl-pc" style="top:${top}px"></div>`;
    }
    editorHighlights.innerHTML = hlHtml;
}

function jumpToEditorLine(lineNumber) {
    if (!lineNumber || lineNumber < 1) return;
    switchView("code");
    const lines = editor.value.split("\n");
    const idx = Math.min(lineNumber - 1, lines.length - 1);
    let pos = 0;
    for (let i = 0; i < idx; i++) pos += lines[i].length + 1;

    editor.focus();
    editor.setSelectionRange(pos, pos + lines[idx].length);
    const targetScroll = Math.max(0, idx * 21 - editor.clientHeight / 3);
    editor.scrollTop = targetScroll;
    renderEditorDecorations();
}

editor.addEventListener("input", () => {
    errorLineSet.clear();
    renderEditorDecorations();
});

editor.addEventListener("scroll", () => {
    gutter.scrollTop = editor.scrollTop;
    renderEditorDecorations();
});

editor.addEventListener("keydown", e => {
    if (e.key === "Tab") {
        e.preventDefault();
        const start = editor.selectionStart;
        const end = editor.selectionEnd;
        editor.value = editor.value.slice(0, start) + "    " + editor.value.slice(end);
        editor.selectionStart = editor.selectionEnd = start + 4;
        renderEditorDecorations();
    } else if (e.ctrlKey && e.key === "Enter") {
        e.preventDefault();
        assembleAndLoad(true);
    }
});

// =====================================================================
// Semantic Analysis of Each RTL Cycle (No Fake Data — Derived from Real State)
// =====================================================================
function analyzeCycleSemantics(st, oldState, executedSc) {
    const rtl = st.last_rtl || "";
    const op = st.opcode;

    if (executedSc < 0) {
        return {
            role: "idle",
            transfer: "IDLE · NO ACTIVE TRANSFER",
            shortTransfer: "Idle",
            blocks: [],
            wires: [],
            memOp: "—",
            regOp: "—",
            aluOp: "IDLE"
        };
    }

    // T0: MAR <- PC
    if (executedSc === 0) {
        return {
            role: "read",
            transfer: `PC → MAR : ${hex32(st.mar)}`,
            shortTransfer: `PC → MAR (${hex32(st.mar)})`,
            blocks: ["svg-pc", "svg-mar"],
            wires: ["wire-pc", "wire-mar"],
            memOp: "Addr Ready",
            regOp: "—",
            aluOp: "IDLE"
        };
    }

    // T1: IR <- M[MAR], PC <- PC + 4
    if (executedSc === 1) {
        return {
            role: "read",
            transfer: `M[${hexN(st.mar, 4)}] → IR : ${hex32(st.ir)}`,
            shortTransfer: `M[${hexN(st.mar, 4)}] → IR (${hex32(st.ir)})`,
            blocks: ["svg-mar", "svg-mem", "svg-ir", "svg-pc"],
            wires: ["wire-mar-mem", "wire-mar", "wire-ir", "wire-pc"],
            memOp: `RD ${hex32(st.ir)}`,
            regOp: "—",
            aluOp: "PC + 4"
        };
    }

    // T2: Decode Opcode/Funct3/Funct7
    if (executedSc === 2) {
        return {
            role: "alu",
            transfer: `DECODE IR → ${st.current_instruction} (OP ${binPad(st.opcode, 7)})`,
            shortTransfer: `Decode ${st.current_instruction}`,
            blocks: ["svg-ir"],
            wires: [],
            memOp: "—",
            regOp: "—",
            aluOp: `DEC ${st.current_instruction}`
        };
    }

    // T3: GAR / IMM extraction
    if (executedSc === 3) {
        if (op === 0x37 || op === 0x17 || op === 0x6F) {
            return {
                role: "read",
                transfer: `IR → IMM (${hex32(st.imm)}), GAR ← x${st.gar}`,
                shortTransfer: `IMM=${hex32(st.imm)}, GAR=x${st.gar}`,
                blocks: ["svg-ir", "svg-imm", "svg-gar"],
                wires: ["wire-ir-imm", "wire-ir", "wire-gar"],
                memOp: "—",
                regOp: `Sel x${st.gar}`,
                aluOp: "IDLE"
            };
        }
        if (op === 0x73 || op === 0x0F) {
            return {
                role: "pc",
                transfer: `${st.current_instruction} (${st.halted ? "HALT" : "SYS"})`,
                shortTransfer: st.current_instruction,
                blocks: ["svg-ir"],
                wires: [],
                memOp: "—",
                regOp: "—",
                aluOp: st.current_instruction
            };
        }
        return {
            role: "read",
            transfer: `IR[19:15] → GAR : x${st.gar} (${ABI_NAMES[st.gar] || "?"})`,
            shortTransfer: `GAR ← x${st.gar}`,
            blocks: ["svg-ir", "svg-gar"],
            wires: ["wire-ir", "wire-gar"],
            memOp: "—",
            regOp: `Sel x${st.gar}`,
            aluOp: "IDLE"
        };
    }

    // T4
    if (executedSc === 4) {
        if (op === 0x37) { // LUI writeback
            return {
                role: "write",
                transfer: `IMM → G[x${st.gar}] : ${hex32(st.imm)}`,
                shortTransfer: `G[x${st.gar}] ← ${hex32(st.imm)}`,
                blocks: ["svg-imm", "svg-gar", "svg-regbank"],
                wires: ["wire-ir", "wire-gar", "wire-gar-reg"],
                memOp: "—",
                regOp: `WR x${st.gar}`,
                aluOp: "LUI"
            };
        }
        if (op === 0x17) { // AUIPC RS2 <- IMM
            return {
                role: "read",
                transfer: `IMM → RS2 : ${hex32(st.rs2)}`,
                shortTransfer: `RS2 ← ${hex32(st.rs2)}`,
                blocks: ["svg-imm", "svg-rs2"],
                wires: ["wire-ir", "wire-pc"],
                memOp: "—",
                regOp: "—",
                aluOp: "AUIPC"
            };
        }
        if (op === 0x6F) { // JAL link
            return {
                role: "write",
                transfer: `PC+4 → G[x${st.gar}] : ${hex32(st.pc)}`,
                shortTransfer: `G[x${st.gar}] ← ${hex32(st.pc)}`,
                blocks: ["svg-pc", "svg-gar", "svg-regbank"],
                wires: ["wire-pc", "wire-gar", "wire-gar-reg"],
                memOp: "—",
                regOp: `WR x${st.gar}`,
                aluOp: "LINK"
            };
        }
        return {
            role: "read",
            transfer: `REG FILE → RS1 : ${hex32(st.rs1)} (GAR ← x${st.gar})`,
            shortTransfer: `RS1 ← ${hex32(st.rs1)}`,
            blocks: ["svg-gar", "svg-regbank", "svg-rs1", ...(op === 0x13 || op === 0x03 || op === 0x67 ? ["svg-imm"] : [])],
            wires: ["wire-gar-reg", "wire-gar", "wire-pc"],
            memOp: "—",
            regOp: `RD ${hex32(st.rs1)}`,
            aluOp: "IDLE"
        };
    }

    // T5
    if (executedSc === 5) {
        if (op === 0x6F) { // JAL PC jump
            return {
                role: "pc",
                transfer: `PC + IMM → PC : ${hex32(st.pc)}`,
                shortTransfer: `PC ← ${hex32(st.pc)}`,
                blocks: ["svg-pc", "svg-imm", "svg-alu"],
                wires: ["wire-pc-alu", "wire-imm-alu", "wire-alu", "wire-pc"],
                memOp: "—",
                regOp: "—",
                aluOp: "JAL TARGET"
            };
        }
        if (op === 0x17) { // AUIPC writeback
            const written = st.registers[st.gar] ?? 0;
            return {
                role: "write",
                transfer: `ALU(PC+RS2) → G[x${st.gar}] : ${hex32(written)}`,
                shortTransfer: `G[x${st.gar}] ← ${hex32(written)}`,
                blocks: ["svg-pc", "svg-rs2", "svg-alu", "svg-gar", "svg-regbank"],
                wires: ["wire-pc-alu", "wire-rs2-alu", "wire-alu", "wire-gar", "wire-gar-reg"],
                memOp: "—",
                regOp: `WR x${st.gar}`,
                aluOp: "AUIPC"
            };
        }
        if (op === 0x13) { // I-ALU writeback
            const written = st.registers[st.gar] ?? 0;
            return {
                role: "write",
                transfer: `ALU(${st.current_instruction}) → G[x${st.gar}] : ${hex32(written)}`,
                shortTransfer: `G[x${st.gar}] ← ${hex32(written)}`,
                blocks: ["svg-rs1", "svg-imm", "svg-alu", "svg-gar", "svg-regbank"],
                wires: ["wire-rs1-alu", "wire-imm-alu", "wire-alu", "wire-gar", "wire-gar-reg"],
                memOp: "—",
                regOp: `WR x${st.gar}`,
                aluOp: st.current_instruction
            };
        }
        if (op === 0x03) { // Load effective address
            return {
                role: "alu",
                transfer: `RS1 + IMM → MAR : ${hex32(st.mar)}`,
                shortTransfer: `MAR ← ${hex32(st.mar)}`,
                blocks: ["svg-rs1", "svg-imm", "svg-alu", "svg-mar"],
                wires: ["wire-rs1-alu", "wire-imm-alu", "wire-alu", "wire-mar"],
                memOp: `ADDR ${hexN(st.mar, 4)}`,
                regOp: "—",
                aluOp: "EFF ADDR"
            };
        }
        if (op === 0x67) { // JALR link
            const written = st.registers[st.gar] ?? 0;
            return {
                role: "write",
                transfer: `PC+4 → G[x${st.gar}] : ${hex32(written)}`,
                shortTransfer: `G[x${st.gar}] ← ${hex32(written)}`,
                blocks: ["svg-pc", "svg-gar", "svg-regbank"],
                wires: ["wire-pc", "wire-gar", "wire-gar-reg"],
                memOp: "—",
                regOp: `WR x${st.gar}`,
                aluOp: "LINK"
            };
        }
        return {
            role: "read",
            transfer: `REG FILE → RS2 : ${hex32(st.rs2)}`,
            shortTransfer: `RS2 ← ${hex32(st.rs2)}`,
            blocks: ["svg-gar", "svg-regbank", "svg-rs2", ...(op === 0x23 || op === 0x63 ? ["svg-imm"] : [])],
            wires: ["wire-gar-reg", "wire-gar", "wire-pc"],
            memOp: "—",
            regOp: `RD ${hex32(st.rs2)}`,
            aluOp: "IDLE"
        };
    }

    // T6
    if (executedSc === 6) {
        if (op === 0x03) { // Load Read Memory -> Reg
            const loaded = st.registers[st.gar] ?? 0;
            return {
                role: "read",
                transfer: `M[${hexN(st.mar, 4)}] → G[x${st.gar}] : ${hex32(loaded)}`,
                shortTransfer: `G[x${st.gar}] ← M[${hexN(st.mar, 4)}]`,
                blocks: ["svg-mar", "svg-mem", "svg-gar", "svg-regbank"],
                wires: ["wire-mar-mem", "wire-mar", "wire-gar", "wire-gar-reg"],
                memOp: `RD ${hex32(loaded)}`,
                regOp: `WR x${st.gar}`,
                aluOp: "LOAD"
            };
        }
        if (op === 0x67) { // JALR target PC
            return {
                role: "pc",
                transfer: `(RS1 + IMM) & ~1 → PC : ${hex32(st.pc)}`,
                shortTransfer: `PC ← ${hex32(st.pc)}`,
                blocks: ["svg-rs1", "svg-imm", "svg-alu", "svg-pc"],
                wires: ["wire-rs1-alu", "wire-imm-alu", "wire-alu", "wire-pc"],
                memOp: "—",
                regOp: "—",
                aluOp: "JALR"
            };
        }
        if (op === 0x23) { // Store effective address
            return {
                role: "alu",
                transfer: `RS1 + IMM → MAR : ${hex32(st.mar)}`,
                shortTransfer: `MAR ← ${hex32(st.mar)}`,
                blocks: ["svg-rs1", "svg-imm", "svg-alu", "svg-mar"],
                wires: ["wire-rs1-alu", "wire-imm-alu", "wire-alu", "wire-mar"],
                memOp: `ADDR ${hexN(st.mar, 4)}`,
                regOp: "—",
                aluOp: "EFF ADDR"
            };
        }
        if (op === 0x63 || (op === 0x33 && (st.funct3 === 0x2 || st.funct3 === 0x3) && st.funct7 !== 0x01)) {
            return {
                role: "alu",
                transfer: `CMP RS1 − RS2 → Flags (P:${st.flags.p ? 1 : 0} N:${st.flags.n ? 1 : 0} Z:${st.flags.z ? 1 : 0})`,
                shortTransfer: `ALU CMP → P:${st.flags.p ? 1 : 0} N:${st.flags.n ? 1 : 0} Z:${st.flags.z ? 1 : 0}`,
                blocks: ["svg-rs1", "svg-rs2", "svg-alu"],
                wires: ["wire-rs1-alu", "wire-rs2-alu"],
                memOp: "—",
                regOp: "—",
                aluOp: `CMP (${st.current_instruction})`
            };
        }
        // R-type Writeback
        const written = st.registers[st.gar] ?? 0;
        return {
            role: "write",
            transfer: `ALU(${st.current_instruction}) → G[x${st.gar}] : ${hex32(written)}`,
            shortTransfer: `G[x${st.gar}] ← ${hex32(written)}`,
            blocks: ["svg-rs1", "svg-rs2", "svg-alu", "svg-gar", "svg-regbank"],
            wires: ["wire-rs1-alu", "wire-rs2-alu", "wire-alu", "wire-gar", "wire-gar-reg"],
            memOp: "—",
            regOp: `WR x${st.gar}`,
            aluOp: st.current_instruction
        };
    }

    // T7
    if (executedSc === 7) {
        if (op === 0x23) { // Store Memory Write
            return {
                role: "write",
                transfer: `RS2 → M[${hexN(st.mar, 4)}] : ${hex32(st.rs2)}`,
                shortTransfer: `M[${hexN(st.mar, 4)}] ← ${hex32(st.rs2)}`,
                blocks: ["svg-rs2", "svg-mar", "svg-mem"],
                wires: ["wire-pc", "wire-mar", "wire-mar-mem"],
                memOp: `WR ${hex32(st.rs2)}`,
                regOp: "—",
                aluOp: "STORE"
            };
        }
        if (op === 0x63) { // Branch PC update
            const taken = rtl.includes("Taken");
            return {
                role: taken ? "pc" : "alu",
                transfer: taken ? `BRANCH TAKEN → PC : ${hex32(st.pc)}` : `BRANCH NOT TAKEN (PC = ${hex32(st.pc)})`,
                shortTransfer: taken ? `Branch → ${hex32(st.pc)}` : "Branch Not Taken",
                blocks: taken ? ["svg-alu", "svg-imm", "svg-pc"] : ["svg-alu"],
                wires: taken ? ["wire-imm-alu", "wire-alu", "wire-pc"] : [],
                memOp: "—",
                regOp: "—",
                aluOp: taken ? "TAKEN" : "NOT TAKEN"
            };
        }
        // SLT/SLTU writeback
        const written = st.registers[st.gar] ?? 0;
        return {
            role: "write",
            transfer: `Flag N → G[x${st.gar}] : ${written}`,
            shortTransfer: `G[x${st.gar}] ← ${written}`,
            blocks: ["svg-alu", "svg-gar", "svg-regbank"],
            wires: ["wire-alu", "wire-gar", "wire-gar-reg"],
            memOp: "—",
            regOp: `WR x${st.gar}`,
            aluOp: st.current_instruction
        };
    }

    return {
        role: "idle",
        transfer: "IDLE",
        shortTransfer: "Idle",
        blocks: [],
        wires: [],
        memOp: "—",
        regOp: "—",
        aluOp: "IDLE"
    };
}

// =====================================================================
// API Helpers & Playback
// =====================================================================
async function apiPost(url, body = {}) {
    const res = await fetch(url, {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(body)
    });
    return await res.json();
}

function stopPlayback() {
    if (playTimer !== null) {
        clearInterval(playTimer);
        playTimer = null;
    }
    const btn = document.getElementById("btn-play");
    btn.classList.remove("playing");
    document.getElementById("label-play").textContent = "Play";
}

function startPlayback() {
    stopPlayback();
    const intervalMs = Number(document.getElementById("play-speed").value) || 220;
    const btn = document.getElementById("btn-play");
    btn.classList.add("playing");
    document.getElementById("label-play").textContent = "Pause";

    playTimer = setInterval(async () => {
        const data = await apiPost("/api/step-cycle");
        if (!data.ok) {
            stopPlayback();
            showFeedback(data.error, true);
            return;
        }
        renderState(data, false, true);
        if (data.state && data.state.halted) {
            stopPlayback();
        }
    }, intervalMs);
}

function showFeedback(message, isError = false, errorLines = []) {
    if (!message && errorLines.length === 0) {
        feedbackBox.className = "asm-feedback hidden";
        errorListEl.innerHTML = "";
        return;
    }
    feedbackBox.className = `asm-feedback ${isError ? "is-err" : "is-ok"}`;
    feedbackHead.textContent = isError
        ? `Assembly failed (${errorLines.length || 1} error${errorLines.length === 1 ? "" : "s"})`
        : message;

    errorListEl.innerHTML = "";
    if (isError) {
        const items = errorLines.length > 0 ? errorLines : [{ line: null, message }];
        items.forEach(item => {
            const btn = document.createElement("button");
            btn.type = "button";
            btn.className = "err-item";
            btn.innerHTML = `
                <span class="err-ln">${item.line ? `Line ${item.line}` : "Error"}</span>
                <span>${escapeHtml(item.message)}</span>
            `;
            if (item.line) {
                btn.addEventListener("click", () => jumpToEditorLine(item.line));
            }
            errorListEl.appendChild(btn);
        });
    }
}

// =====================================================================
// Render All Views (Instant Switch, Zero State Loss)
// =====================================================================
function updateDatapathSvg(st, sem) {
    document.getElementById("svg-val-pc").textContent = hex32(st.pc);
    document.getElementById("svg-val-mar").textContent = hex32(st.mar);
    document.getElementById("svg-val-ir").textContent = hex32(st.ir);
    document.getElementById("svg-val-ir-meta").textContent =
        `OP:${hexN(st.opcode, 2).slice(2)} · F3:${st.funct3} · F7:${hexN(st.funct7, 2).slice(2)}`;
    document.getElementById("svg-val-gar").textContent = `x${st.gar} (${ABI_NAMES[st.gar] || "?"})`;
    document.getElementById("svg-val-rs1").textContent = hex32(st.rs1);
    document.getElementById("svg-val-rs2").textContent = hex32(st.rs2);
    document.getElementById("svg-val-imm").textContent = hex32(st.imm);
    document.getElementById("svg-val-imm-dec").textContent = `Signed: ${st.imm | 0}`;
    document.getElementById("svg-val-inst").textContent = `Inst: ${st.current_instruction || "N/A"}`;
    document.getElementById("svg-val-flags").textContent =
        `P:${st.flags.p ? 1 : 0}  N:${st.flags.n ? 1 : 0}  Z:${st.flags.z ? 1 : 0}`;
    document.getElementById("svg-val-sc").textContent = st.halted ? "HALTED" : `SC: T${st.sc}`;
    document.getElementById("svg-val-mem-op").textContent = sem.memOp;
    document.getElementById("svg-val-reg-op").textContent = sem.regOp;
    document.getElementById("svg-val-alu-op").textContent = sem.aluOp;

    document.getElementById("svg-bus-transfer").textContent = sem.transfer;
    document.getElementById("svg-bus-sc").textContent = st.halted ? "HALTED" : `NEXT: T${st.sc}`;

    const roleClasses = ["active-read", "active-write", "active-alu", "active-pc"];
    const bus = document.getElementById("svg-bus");
    bus.classList.remove(...roleClasses);
    if (sem.role !== "idle") bus.classList.add(`active-${sem.role}`);

    document.querySelectorAll("#datapath-svg .dp-block, #datapath-svg .dp-wire").forEach(el => {
        el.classList.remove(...roleClasses);
    });

    if (sem.role !== "idle") {
        sem.blocks.forEach(id => {
            const el = document.getElementById(id);
            if (el) el.classList.add(`active-${sem.role}`);
        });
        sem.wires.forEach(id => {
            const el = document.getElementById(id);
            if (el) el.classList.add(`active-${sem.role}`);
        });
    }
}

function renderDeltaPanels(latestCycle) {
    // Changed Registers
    const regEl = document.getElementById("delta-regs");
    const regEntries = [...regChangeHistory.values()].sort((a, b) => b.cycle - a.cycle);
    document.getElementById("delta-reg-count").textContent = regEntries.length;

    if (regEntries.length === 0) {
        regEl.innerHTML = `<div class="empty-hint">No register writes yet.</div>`;
    } else {
        regEl.innerHTML = "";
        regEntries.forEach(item => {
            const div = document.createElement("div");
            div.className = `delta-row${item.cycle === latestCycle ? " is-latest" : ""}`;
            div.innerHTML = `
                <span class="delta-key">x${item.idx} <span class="dim-cell">(${ABI_NAMES[item.idx]})</span></span>
                <span class="delta-vals">
                    <span class="delta-old">${hex32(item.prev)}</span>
                    <span class="delta-arrow">→</span>
                    <span class="delta-new">${hex32(item.value)} <span class="dim-cell">(${item.value | 0})</span></span>
                </span>
            `;
            regEl.appendChild(div);
        });
    }

    // Changed Memory
    const memEl = document.getElementById("delta-mem");
    const memEntries = [...memChangeHistory.values()].sort((a, b) => b.cycle - a.cycle);
    document.getElementById("delta-mem-count").textContent = memEntries.length;

    if (memEntries.length === 0) {
        memEl.innerHTML = `<div class="empty-hint">No memory writes yet.</div>`;
    } else {
        memEl.innerHTML = "";
        memEntries.forEach(item => {
            const div = document.createElement("div");
            div.className = `delta-row${item.cycle === latestCycle ? " is-latest" : ""}`;
            div.innerHTML = `
                <span class="delta-key">${hex32(item.addr)}</span>
                <span class="delta-vals">
                    <span class="delta-old">${hex32(item.prev)}</span>
                    <span class="delta-arrow">→</span>
                    <span class="delta-new">${hex32(item.value)} <span class="dim-cell">(${item.value | 0})</span></span>
                </span>
            `;
            memEl.appendChild(div);
        });
    }
}

function renderTrace() {
    const body = document.getElementById("trace-body");
    document.getElementById("trace-count").textContent = traceLog.length;
    body.innerHTML = "";
    traceLog.forEach(entry => {
        const tr = document.createElement("tr");
        const tagCls = entry.role !== "idle" ? `trace-tag trace-${entry.role}` : "trace-tag";
        tr.innerHTML = `
            <td class="dim-cell">${entry.cycle}</td>
            <td><span class="${tagCls}">${escapeHtml(entry.inst)}</span></td>
            <td>${hexN(entry.pc, 4)}</td>
            <td>${escapeHtml(entry.rtl)}</td>
        `;
        body.appendChild(tr);
    });
    const wrap = body.closest(".scroll-area");
    if (wrap) wrap.scrollTop = wrap.scrollHeight;
}

function renderState(data, resetDiff = false, appendTrace = false) {
    if (!data || !data.state) return;
    const st = data.state;
    const oldState = resetDiff ? null : prevState;
    lastState = st;

    if (Array.isArray(data.listing)) {
        lastListing = data.listing;
    }

    if (resetDiff) {
        prevRegisters = [...st.registers];
        regChangeHistory.clear();
        memChangeHistory.clear();
    }

    // Track register diffs (old -> new)
    if (!resetDiff) {
        st.registers.forEach((val, idx) => {
            if (val !== prevRegisters[idx]) {
                regChangeHistory.set(idx, {
                    idx,
                    prev: prevRegisters[idx],
                    value: val,
                    cycle: st.cycles
                });
            }
        });
    }

    // Track real memory diffs reported by bridge.py
    if (Array.isArray(data.mem_changes)) {
        data.mem_changes.forEach(ch => {
            memChangeHistory.set(ch.addr, {
                addr: ch.addr,
                prev: ch.prev,
                value: ch.value,
                cycle: st.cycles
            });
        });
    }

    // Determine executed T-cycle from RTL string
    const rtlMatch = /^T([0-7])/.exec(st.last_rtl || "");
    const executedSc = rtlMatch ? Number(rtlMatch[1]) : -1;
    const sem = analyzeCycleSemantics(st, oldState, executedSc);

    // Append to RTL trace
    if (appendTrace && st.cycles > 0) {
        traceLog.push({
            cycle: st.cycles,
            inst: st.current_instruction || "FETCH",
            pc: st.pc,
            rtl: st.last_rtl || "",
            role: sem.role
        });
        if (traceLog.length > 400) traceLog.shift();
        renderTrace();
    }

    // 1. Persistent Topbar Telemetry
    document.getElementById("metric-cycles").textContent = st.cycles;
    document.getElementById("metric-insts").textContent = st.instructions;
    document.getElementById("metric-cpi").textContent =
        st.instructions > 0 ? (st.cycles / st.instructions).toFixed(2) : "—";

    const statusPill = document.getElementById("metric-status");
    if (st.halted) {
        statusPill.textContent = "HALTED";
        statusPill.className = "status-pill status-halted";
    } else if (st.cycles === 0) {
        statusPill.textContent = "READY";
        statusPill.className = "status-pill status-ready";
    } else {
        statusPill.textContent = "ACTIVE";
        statusPill.className = "status-pill status-active";
    }

    // 2. Continuous T0-T7 Timeline
    document.querySelectorAll("#sc-timeline .tl-step").forEach(node => {
        const scVal = Number(node.dataset.sc);
        node.classList.remove("done", "next", "current-read", "current-write", "current-alu", "current-pc");
        if (executedSc >= 0 && scVal === executedSc) {
            node.classList.add(`current-${sem.role === "idle" ? "read" : sem.role}`);
        } else if (executedSc >= 0 && scVal < executedSc) {
            node.classList.add("done");
        }
        if (!st.halted && scVal === st.sc && scVal !== executedSc) {
            node.classList.add("next");
        }
    });

    document.querySelectorAll("#sc-timeline .tl-connector").forEach(conn => {
        const after = Number(conn.dataset.after);
        conn.classList.toggle("done", executedSc > after);
    });

    document.getElementById("current-inst").textContent = st.current_instruction || "N/A";
    document.getElementById("last-rtl").textContent = st.last_rtl || "IDLE";
    document.getElementById("datapath-phase-chip").textContent =
        st.halted ? "Halted" : (executedSc >= 0 ? `Ran T${executedSc} · Next T${st.sc}` : "Ready · Next T0");

    const busPill = document.getElementById("bus-transfer-pill");
    busPill.className = `bus-pill role-${sem.role}`;
    document.getElementById("bus-transfer-text").textContent = sem.shortTransfer;

    // 3. Hero SVG Datapath
    updateDatapathSvg(st, sem);

    // 4. 32-bit IR Field Breakdown (Fixed Semantic Field Colors)
    const ir = st.ir >>> 0;
    const f7 = (ir >>> 25) & 0x7f;
    const rs2 = (ir >>> 20) & 0x1f;
    const rs1 = (ir >>> 15) & 0x1f;
    const f3 = (ir >>> 12) & 0x07;
    const rd = (ir >>> 7) & 0x1f;
    const op = ir & 0x7f;

    document.getElementById("bf-funct7").textContent = binPad(f7, 7);
    document.getElementById("bf-funct7-hex").textContent = hexN(f7, 2);
    document.getElementById("bf-rs2").textContent = binPad(rs2, 5);
    document.getElementById("bf-rs2-dec").textContent = `x${rs2} (${ABI_NAMES[rs2]})`;
    document.getElementById("bf-rs1").textContent = binPad(rs1, 5);
    document.getElementById("bf-rs1-dec").textContent = `x${rs1} (${ABI_NAMES[rs1]})`;
    document.getElementById("bf-funct3").textContent = binPad(f3, 3);
    document.getElementById("bf-funct3-hex").textContent = hexN(f3, 1);
    document.getElementById("bf-rd").textContent = binPad(rd, 5);
    document.getElementById("bf-rd-dec").textContent = `x${rd} (${ABI_NAMES[rd]})`;
    document.getElementById("bf-opcode").textContent = binPad(op, 7);
    document.getElementById("bf-opcode-hex").textContent = hexN(op, 2);

    // 5. Internal Registers & Flags (with previous value readout)
    const setInternal = (rowId, valId, prevId, text, field, formatPrev) => {
        document.getElementById(valId).textContent = text;
        const row = document.getElementById(rowId);
        const prevEl = document.getElementById(prevId);
        const changed = oldState !== null && oldState[field] !== st[field];
        row.classList.toggle("changed", changed);
        prevEl.textContent = changed ? `← ${formatPrev(oldState[field])}` : "";
    };
    setInternal("row-pc",  "dp-pc",  "prev-pc",  hex32(st.pc),  "pc",  hex32);
    setInternal("row-ir",  "dp-ir",  "prev-ir",  hex32(st.ir),  "ir",  hex32);
    setInternal("row-mar", "dp-mar", "prev-mar", hex32(st.mar), "mar", hex32);
    setInternal("row-gar", "dp-gar", "prev-gar", `x${st.gar} (${ABI_NAMES[st.gar] || "?"})`, "gar", v => `x${v}`);
    setInternal("row-rs1", "dp-rs1", "prev-rs1", hex32(st.rs1), "rs1", hex32);
    setInternal("row-rs2", "dp-rs2", "prev-rs2", hex32(st.rs2), "rs2", hex32);
    setInternal("row-imm", "dp-imm", "prev-imm", `${hex32(st.imm)} (${st.imm | 0})`, "imm", v => `${v | 0}`);

    const setFlag = (id, label, on) => {
        const el = document.getElementById(id);
        el.textContent = `${label}:${on ? 1 : 0}`;
        el.classList.toggle("on", !!on);
    };
    setFlag("flag-p", "P", st.flags.p);
    setFlag("flag-n", "N", st.flags.n);
    setFlag("flag-z", "Z", st.flags.z);

    // 6. Active PC Address & Synchronized Editor + Listing + Context Window
    const activePc = st.sc >= 2 ? ((st.pc - 4) >>> 0) : (st.pc >>> 0);
    document.getElementById("context-pc-chip").textContent = `PC ${hex32(activePc)}`;

    let activeListingIdx = -1;
    activeEditorLine = null;
    lastListing.forEach((item, idx) => {
        if (item.address === activePc) {
            activeListingIdx = idx;
            activeEditorLine = item.line || null;
        }
    });
    renderEditorDecorations();

    // Full Listing (Code View)
    const listBody = document.getElementById("listing-body");
    document.getElementById("listing-count").textContent = `${lastListing.length} entries`;
    listBody.innerHTML = "";
    let activeListRow = null;
    lastListing.forEach((item, idx) => {
        const tr = document.createElement("tr");
        if (idx === activeListingIdx) {
            tr.classList.add("row-active-pc");
            activeListRow = tr;
        }
        tr.innerHTML = `
            <td class="col-line">${item.line ?? "—"}</td>
            <td>${item.address_hex}</td>
            <td>${item.code_hex}</td>
            <td>${escapeHtml(item.source)}</td>
        `;
        listBody.appendChild(tr);
    });
    if (activeListRow && activeView === "code") {
        activeListRow.scrollIntoView({ block: "nearest" });
    }

    // Surrounding Instruction Context (Execute View — ±4 entries around active PC)
    const ctxBody = document.getElementById("context-body");
    ctxBody.innerHTML = "";
    if (lastListing.length > 0) {
        const center = activeListingIdx >= 0 ? activeListingIdx : 0;
        const start = Math.max(0, center - 4);
        const end = Math.min(lastListing.length, center + 5);
        for (let i = start; i < end; i++) {
            const item = lastListing[i];
            const tr = document.createElement("tr");
            if (i === activeListingIdx) tr.classList.add("row-active-pc");
            tr.innerHTML = `
                <td>${hexN(item.address, 4)}</td>
                <td class="dim-cell">${item.code_hex}</td>
                <td>${escapeHtml(item.source)}</td>
            `;
            ctxBody.appendChild(tr);
        }
    }

    // 7. Delta Panels (Execute View)
    renderDeltaPanels(st.cycles);

    // 8. Register File (Inspect View)
    const nonZeroOnly = document.getElementById("toggle-nonzero").checked;
    const regFormat = document.getElementById("reg-format").value;
    const headerMap = { signed: "Signed", unsigned: "Unsigned", binary: "Binary (32-bit)" };
    document.getElementById("reg-val-header").textContent = headerMap[regFormat] || "Signed";

    const regBody = document.getElementById("registers-body");
    regBody.innerHTML = "";
    st.registers.forEach((val, idx) => {
        const changedNow = !resetDiff && val !== prevRegisters[idx];
        const hist = regChangeHistory.get(idx);
        if (nonZeroOnly && val === 0 && !changedNow && idx !== 0) return;

        let formattedVal = String(val | 0);
        if (regFormat === "unsigned") formattedVal = String(val >>> 0);
        else if (regFormat === "binary") formattedVal = bin32Grouped(val);

        const prevText = hist ? `← ${hex32(hist.prev)}` : "";
        const tr = document.createElement("tr");
        if (changedNow || (hist && hist.cycle === st.cycles && st.cycles > 0)) {
            tr.classList.add("row-changed");
        }
        tr.innerHTML = `
            <td>x${idx}</td>
            <td class="dim-cell">${ABI_NAMES[idx]}</td>
            <td>${hex32(val)}</td>
            <td>${formattedVal}</td>
            <td class="prev-cell">${prevText}</td>
        `;
        regBody.appendChild(tr);
    });
    prevRegisters = [...st.registers];

    // 9. Memory Explorer (Inspect View)
    const memNonZero = document.getElementById("toggle-mem-nonzero").checked;
    const memBody = document.getElementById("memory-body");
    memBody.innerHTML = "";
    const writeWordAddr = st.last_mem_write_addr >= 0 ? (st.last_mem_write_addr & ~3) : -1;

    st.memory.forEach(cell => {
        const hist = memChangeHistory.get(cell.addr);
        if (memNonZero && cell.word === 0 && cell.addr !== writeWordAddr && cell.addr !== activePc && !hist) {
            return;
        }
        const tr = document.createElement("tr");
        if (cell.addr === writeWordAddr || (hist && hist.cycle === st.cycles && st.cycles > 0)) {
            tr.classList.add("row-changed");
        } else if (cell.addr === activePc) {
            tr.classList.add("row-active-pc");
        }
        tr.innerHTML = `
            <td>${hex32(cell.addr)}</td>
            <td>${hex32(cell.word)}</td>
            <td class="dim-cell">${leBytes(cell.word)}</td>
            <td>${cell.word | 0}</td>
            <td class="prev-cell">${hist ? `← ${hex32(hist.prev)}` : ""}</td>
        `;
        memBody.appendChild(tr);
    });

    prevState = st;
}

// =====================================================================
// Actions & Event Bindings
// =====================================================================
async function assembleAndLoad(autoSwitchToExecute = true) {
    stopPlayback();
    errorLineSet.clear();
    showFeedback("");

    const data = await apiPost("/api/assemble", { source: editor.value });
    if (!data.ok) {
        const errs = Array.isArray(data.error_lines) ? data.error_lines : [];
        errs.forEach(e => {
            if (e.line) errorLineSet.add(e.line);
        });
        showFeedback(data.error || "Assembly failed.", true, errs);
        switchView("code");
        renderEditorDecorations();
        if (errs.length > 0 && errs[0].line) {
            jumpToEditorLine(errs[0].line);
        }
        return;
    }

    traceLog = [];
    renderTrace();
    showFeedback(`Assembled ${data.listing.length} entries into 64KB memory.`, false);
    renderState(data, true, false);
    if (autoSwitchToExecute) {
        switchView("execute");
    }
}

async function doStepCycle() {
    stopPlayback();
    const data = await apiPost("/api/step-cycle");
    if (!data.ok) return showFeedback(data.error, true);
    renderState(data, false, true);
}

async function doStepInst() {
    stopPlayback();
    const data = await apiPost("/api/step-inst");
    if (!data.ok) return showFeedback(data.error, true);
    renderState(data, false, true);
}

async function doRun() {
    stopPlayback();
    const data = await apiPost("/api/run", { max_cycles: 100000 });
    if (!data.ok) return showFeedback(data.error, true);
    renderState(data, false, true);
}

async function doReset() {
    stopPlayback();
    const data = await apiPost("/api/reset");
    if (!data.ok) return showFeedback(data.error, true);
    traceLog = [];
    renderTrace();
    renderState(data, true, false);
}

async function jumpMemory(addrStr) {
    document.getElementById("mem-addr-input").value = addrStr;
    const data = await apiPost("/api/memory-window", { start: addrStr, words: 64 });
    if (!data.ok) return showFeedback(data.error, true);
    renderState(data, false, false);
}

// Button listeners
document.querySelectorAll(".view-tab").forEach(btn => {
    btn.addEventListener("click", () => switchView(btn.dataset.view));
});

document.getElementById("btn-assemble").addEventListener("click", () => assembleAndLoad(true));
document.getElementById("btn-cycle").addEventListener("click", doStepCycle);
document.getElementById("btn-inst").addEventListener("click", doStepInst);
document.getElementById("btn-run").addEventListener("click", doRun);
document.getElementById("btn-reset").addEventListener("click", doReset);

document.getElementById("btn-play").addEventListener("click", () => {
    if (playTimer !== null) stopPlayback();
    else startPlayback();
});

document.getElementById("play-speed").addEventListener("change", () => {
    if (playTimer !== null) startPlayback();
});

document.getElementById("btn-theme").addEventListener("click", toggleTheme);

document.getElementById("btn-shortcuts").addEventListener("click", () => {
    shortcutsModal.classList.toggle("hidden");
});
document.getElementById("btn-close-shortcuts").addEventListener("click", () => {
    shortcutsModal.classList.add("hidden");
});
shortcutsModal.addEventListener("click", e => {
    if (e.target === shortcutsModal) shortcutsModal.classList.add("hidden");
});

document.getElementById("btn-clear-trace").addEventListener("click", () => {
    traceLog = [];
    renderTrace();
});

document.getElementById("btn-mem-jump").addEventListener("click", () => {
    jumpMemory(document.getElementById("mem-addr-input").value);
});
document.getElementById("mem-addr-input").addEventListener("keydown", e => {
    if (e.key === "Enter") jumpMemory(e.target.value);
});

document.querySelectorAll("[data-jump]").forEach(btn => {
    btn.addEventListener("click", () => jumpMemory(btn.dataset.jump));
});

["toggle-nonzero", "reg-format", "toggle-mem-nonzero"].forEach(id => {
    document.getElementById(id).addEventListener("change", () => {
        if (lastState) renderState({ state: lastState, listing: lastListing }, false, false);
    });
});

sampleSelect.addEventListener("change", () => {
    editor.value = SAMPLES[sampleSelect.value];
    errorLineSet.clear();
    renderEditorDecorations();
    assembleAndLoad(false);
});

// Global Keyboard Shortcuts (Single-key disabled while typing in inputs/editor)
document.addEventListener("keydown", e => {
    if (e.key === "Escape" && !shortcutsModal.classList.contains("hidden")) {
        shortcutsModal.classList.add("hidden");
        return;
    }

    if (e.ctrlKey && e.key === "Enter") {
        e.preventDefault();
        assembleAndLoad(true);
        return;
    }

    const tag = (e.target && e.target.tagName) ? e.target.tagName.toUpperCase() : "";
    if (tag === "TEXTAREA" || tag === "INPUT" || tag === "SELECT" || e.ctrlKey || e.metaKey || e.altKey) {
        return;
    }

    const key = e.key.toLowerCase();
    if (key === "1") switchView("code");
    else if (key === "2") switchView("execute");
    else if (key === "3") switchView("inspect");
    else if (key === "c") doStepCycle();
    else if (key === "s") doStepInst();
    else if (e.code === "Space") {
        e.preventDefault();
        if (playTimer !== null) stopPlayback();
        else startPlayback();
    } else if (key === "r") doRun();
    else if (key === "x") doReset();
    else if (key === "t") toggleTheme();
    else if (e.key === "?") shortcutsModal.classList.toggle("hidden");
});

// Boot Sequence
applyTheme(localStorage.getItem("riscv-workbench-theme") || "dark");
editor.value = SAMPLES.fibonacci;
renderEditorDecorations();
assembleAndLoad(true);