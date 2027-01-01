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

let lastState = null;
let prevRegisters = new Array(32).fill(0);
let lastListing = [];

const editor = document.getElementById("asm-editor");
const sampleSelect = document.getElementById("sample-select");
const statusBanner = document.getElementById("status-banner");

function hex32(val) {
    return "0x" + ((val >>> 0).toString(16).toUpperCase().padStart(8, "0"));
}

function leBytes(word) {
    const u = word >>> 0;
    const b = [u & 0xff, (u >>> 8) & 0xff, (u >>> 16) & 0xff, (u >>> 24) & 0xff];
    return b.map(x => x.toString(16).toUpperCase().padStart(2, "0")).join(" ");
}

function showStatus(message, isError = false) {
    if (!message) {
        statusBanner.className = "status-banner hidden";
        return;
    }
    statusBanner.textContent = message;
    statusBanner.className = `status-banner ${isError ? "error" : "ok"}`;
}

async function apiPost(url, body = {}) {
    const res = await fetch(url, {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(body)
    });
    return await res.json();
}

function renderState(data, resetDiff = false) {
    if (!data || !data.state) return;
    const st = data.state;
    lastState = st;
    if (Array.isArray(data.listing)) {
        lastListing = data.listing;
    }

    if (resetDiff) {
        prevRegisters = [...st.registers];
    }

    // Metrics
    document.getElementById("metric-cycles").textContent = st.cycles;
    document.getElementById("metric-insts").textContent = st.instructions;
    const statusPill = document.getElementById("metric-status");
    statusPill.textContent = st.halted ? "HALTED" : "RUNNING";
    statusPill.className = `pill ${st.halted ? "pill-halted" : "pill-ready"}`;

    // T0-T7 strip
    document.querySelectorAll("#sc-strip .sc-node").forEach(node => {
        const scVal = Number(node.dataset.sc);
        node.classList.toggle("active", scVal === st.sc);
    });

    // RTL banner & Datapath cards
    document.getElementById("current-inst").textContent = st.current_instruction || "N/A";
    document.getElementById("last-rtl").textContent = st.last_rtl || "IDLE";
    document.getElementById("dp-pc").textContent = hex32(st.pc);
    document.getElementById("dp-ir").textContent = hex32(st.ir);
    document.getElementById("dp-mar").textContent = hex32(st.mar);
    document.getElementById("dp-gar").textContent = `x${st.gar} (${ABI_NAMES[st.gar] || "?"})`;
    document.getElementById("dp-rs1").textContent = hex32(st.rs1);
    document.getElementById("dp-rs2").textContent = hex32(st.rs2);
    document.getElementById("dp-imm").textContent = `${hex32(st.imm)} (${st.imm | 0})`;

    // Flags
    const setFlag = (id, label, on) => {
        const el = document.getElementById(id);
        el.textContent = `${label}:${on ? 1 : 0}`;
        el.classList.toggle("on", !!on);
    };
    setFlag("flag-p", "P", st.flags.p);
    setFlag("flag-n", "N", st.flags.n);
    setFlag("flag-z", "Z", st.flags.z);

    // Registers table
    const nonZeroOnly = document.getElementById("toggle-nonzero").checked;
    const regBody = document.getElementById("registers-body");
    regBody.innerHTML = "";
    st.registers.forEach((val, idx) => {
        const changed = !resetDiff && val !== prevRegisters[idx];
        if (nonZeroOnly && val === 0 && !changed && idx !== 0) return;
        const tr = document.createElement("tr");
        if (changed) tr.classList.add("row-changed");
        tr.innerHTML = `
            <td>x${idx}</td>
            <td class="muted">${ABI_NAMES[idx]}</td>
            <td>${hex32(val)}</td>
            <td>${val | 0}</td>
        `;
        regBody.appendChild(tr);
    });
    prevRegisters = [...st.registers];

    // Active instruction address (PC increments at T1, so during T2-T7 current inst is PC - 4)
    const activePc = st.sc >= 2 ? ((st.pc - 4) >>> 0) : (st.pc >>> 0);

    // Listing table
    const listBody = document.getElementById("listing-body");
    document.getElementById("listing-count").textContent = `${lastListing.length} entries`;
    listBody.innerHTML = "";
    lastListing.forEach(item => {
        const tr = document.createElement("tr");
        if (item.address === activePc) tr.classList.add("row-active-pc");
        tr.innerHTML = `
            <td>${item.address_hex}</td>
            <td>${item.code_hex}</td>
            <td>${escapeHtml(item.source)}</td>
        `;
        listBody.appendChild(tr);
    });

    // Memory table
    const memBody = document.getElementById("memory-body");
    memBody.innerHTML = "";
    const writeWordAddr = st.last_mem_write_addr >= 0 ? (st.last_mem_write_addr & ~3) : -1;
    st.memory.forEach(cell => {
        const tr = document.createElement("tr");
        if (cell.addr === writeWordAddr) {
            tr.classList.add("row-mem-write");
        } else if (cell.addr === activePc) {
            tr.classList.add("row-active-pc");
        }
        tr.innerHTML = `
            <td>${hex32(cell.addr)}</td>
            <td>${hex32(cell.word)}</td>
            <td class="muted">${leBytes(cell.word)}</td>
            <td>${cell.word | 0}</td>
        `;
        memBody.appendChild(tr);
    });
}

function escapeHtml(str) {
    return str
        .replaceAll("&", "&amp;")
        .replaceAll("<", "&lt;")
        .replaceAll(">", "&gt;");
}

async function assembleAndLoad() {
    showStatus("");
    const data = await apiPost("/api/assemble", { source: editor.value });
    if (!data.ok) {
        showStatus(data.error || "Assembly failed.", true);
        return;
    }
    showStatus(`Assembled ${data.listing.length} entries and loaded into 64KB memory.`);
    renderState(data, true);
}

document.getElementById("btn-assemble").addEventListener("click", assembleAndLoad);

document.getElementById("btn-cycle").addEventListener("click", async () => {
    const data = await apiPost("/api/step-cycle");
    if (!data.ok) return showStatus(data.error, true);
    renderState(data);
});

document.getElementById("btn-inst").addEventListener("click", async () => {
    const data = await apiPost("/api/step-inst");
    if (!data.ok) return showStatus(data.error, true);
    renderState(data);
});

document.getElementById("btn-run").addEventListener("click", async () => {
    const data = await apiPost("/api/run", { max_cycles: 100000 });
    if (!data.ok) return showStatus(data.error, true);
    renderState(data);
});

document.getElementById("btn-reset").addEventListener("click", async () => {
    const data = await apiPost("/api/reset");
    if (!data.ok) return showStatus(data.error, true);
    showStatus("Simulator reset.");
    renderState(data, true);
});

async function jumpMemory(addrStr) {
    document.getElementById("mem-addr-input").value = addrStr;
    const data = await apiPost("/api/memory-window", { start: addrStr, words: 64 });
    if (!data.ok) return showStatus(data.error, true);
    renderState(data, true);
}

document.getElementById("btn-mem-jump").addEventListener("click", () => {
    jumpMemory(document.getElementById("mem-addr-input").value);
});

document.querySelectorAll("[data-jump]").forEach(btn => {
    btn.addEventListener("click", () => jumpMemory(btn.dataset.jump));
});

document.getElementById("toggle-nonzero").addEventListener("change", () => {
    if (lastState) renderState({ state: lastState, listing: lastListing }, true);
});

sampleSelect.addEventListener("change", () => {
    editor.value = SAMPLES[sampleSelect.value];
    assembleAndLoad();
});

// Boot with default Fibonacci example
editor.value = SAMPLES.fibonacci;
assembleAndLoad();