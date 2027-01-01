#include "simulator.h"

#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

namespace {

std::string json_escape(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    for (char c : input) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else out.push_back(c);
    }
    return out;
}

std::string format_state_json(const riscv::sim::RiscVSimulator& sim,
                              bool ok = true,
                              const std::string& error = "",
                              uint32_t mem_start = 0,
                              uint32_t mem_words = 64) {
    const auto& st = sim.state();
    const auto& regs = sim.registers().snapshot();
    const auto& mem = sim.memory();

    std::ostringstream oss;
    oss << "{"
        << "\"ok\":" << (ok ? "true" : "false") << ","
        << "\"error\":\"" << json_escape(error) << "\","
        << "\"pc\":" << st.pc << ","
        << "\"ir\":" << st.ir << ","
        << "\"mar\":" << st.mar << ","
        << "\"gar\":" << st.gar << ","
        << "\"rs1\":" << st.rs1 << ","
        << "\"rs2\":" << st.rs2 << ","
        << "\"imm\":" << st.imm << ","
        << "\"opcode\":" << st.opcode << ","
        << "\"funct3\":" << st.funct3 << ","
        << "\"funct7\":" << st.funct7 << ","
        << "\"sc\":" << st.sc << ","
        << "\"flags\":{"
            << "\"p\":" << (st.flag_p ? "true" : "false") << ","
            << "\"n\":" << (st.flag_n ? "true" : "false") << ","
            << "\"z\":" << (st.flag_z ? "true" : "false")
        << "},"
        << "\"halted\":" << (st.halted ? "true" : "false") << ","
        << "\"cycles\":" << st.total_cycles << ","
        << "\"instructions\":" << st.instructions_executed << ","
        << "\"current_instruction\":\"" << json_escape(st.current_instruction) << "\","
        << "\"last_rtl\":\"" << json_escape(st.last_rtl) << "\","
        << "\"last_mem_write_addr\":" << st.last_mem_write_addr << ","
        << "\"registers\":[";

    for (std::size_t i = 0; i < regs.size(); ++i) {
        if (i > 0) oss << ",";
        oss << regs[i];
    }

    oss << "],\"memory\":[";
    bool first_mem = true;
    const uint32_t aligned_start = mem_start & (~3U);
    for (uint32_t i = 0; i < mem_words; ++i) {
        const uint32_t addr = aligned_start + i * 4U;
        if (addr + 3 >= riscv::sim::Memory::SIZE_BYTES) {
            break;
        }
        if (!first_mem) oss << ",";
        first_mem = false;
        oss << "{\"addr\":" << addr << ",\"word\":" << mem.read_word(addr) << "}";
    }
    oss << "]}";
    return oss.str();
}

int run_json_repl() {
    riscv::sim::RiscVSimulator sim;
    uint32_t mem_start = 0;
    uint32_t mem_words = 64;

    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) {
            continue;
        }
        std::istringstream iss(line);
        std::string cmd;
        iss >> cmd;

        try {
            if (cmd == "LOAD") {
                std::string path;
                std::getline(iss >> std::ws, path);
                std::string err;
                if (!sim.load_binary_file(path, err)) {
                    std::cout << format_state_json(sim, false, err, mem_start, mem_words) << std::endl;
                } else {
                    std::cout << format_state_json(sim, true, "", mem_start, mem_words) << std::endl;
                }
            } else if (cmd == "STEP_CYCLE") {
                sim.step_cycle();
                std::cout << format_state_json(sim, true, "", mem_start, mem_words) << std::endl;
            } else if (cmd == "STEP_INST") {
                sim.step_instruction();
                std::cout << format_state_json(sim, true, "", mem_start, mem_words) << std::endl;
            } else if (cmd == "RUN") {
                uint64_t max_cycles = 100000;
                if (iss >> max_cycles) {}
                sim.run(max_cycles);
                std::cout << format_state_json(sim, true, "", mem_start, mem_words) << std::endl;
            } else if (cmd == "RESET") {
                sim.reset();
                std::cout << format_state_json(sim, true, "", mem_start, mem_words) << std::endl;
            } else if (cmd == "MEM_WINDOW") {
                iss >> mem_start >> mem_words;
                if (mem_words == 0 || mem_words > 256) {
                    mem_words = 64;
                }
                std::cout << format_state_json(sim, true, "", mem_start, mem_words) << std::endl;
            } else if (cmd == "STATE") {
                std::cout << format_state_json(sim, true, "", mem_start, mem_words) << std::endl;
            } else if (cmd == "QUIT") {
                break;
            } else {
                std::cout << format_state_json(sim, false, "Unknown command: " + cmd, mem_start, mem_words) << std::endl;
            }
        } catch (const std::exception& e) {
            std::cout << format_state_json(sim, false, e.what(), mem_start, mem_words) << std::endl;
        }
    }
    return 0;
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc >= 2 && std::string(argv[1]) == "--repl") {
        return run_json_repl();
    }

    if (argc < 2) {
        std::cerr << "Usage:\n"
                  << "  riscv-sim <program.bin> [--trace]\n"
                  << "  riscv-sim --repl\n";
        return 1;
    }

    const std::string bin_path = argv[1];
    const bool trace = (argc >= 3 && std::string(argv[2]) == "--trace");

    riscv::sim::RiscVSimulator sim;
    std::string err;
    if (!sim.load_binary_file(bin_path, err)) {
        std::cerr << err << "\n";
        return 1;
    }

    if (trace) {
        while (!sim.state().halted && sim.state().total_cycles < 100000) {
            sim.step_cycle();
            const auto& st = sim.state();
            std::cout << "[Cycle " << std::setw(3) << st.total_cycles << "] "
                      << st.last_rtl << " | PC=0x" << std::hex << std::uppercase
                      << std::setw(8) << std::setfill('0') << st.pc
                      << " IR=0x" << std::setw(8) << st.ir
                      << std::dec << std::setfill(' ') << "\n";
        }
    } else {
        sim.run();
    }

    const auto& st = sim.state();
    const auto& regs = sim.registers().snapshot();
    std::cout << "\nSimulation finished in " << st.total_cycles
              << " cycles (" << st.instructions_executed << " instructions).\n";
    for (std::size_t i = 0; i < regs.size(); ++i) {
        if (regs[i] != 0) {
            std::cout << "  x" << std::setw(2) << std::left << i << " = 0x"
                      << std::hex << std::uppercase << std::setw(8) << std::setfill('0') << regs[i]
                      << " (" << std::dec << std::setfill(' ') << static_cast<int32_t>(regs[i]) << ")\n";
        }
    }
    return 0;
}