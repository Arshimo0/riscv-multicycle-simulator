#ifndef RISCV_SIMULATOR_H
#define RISCV_SIMULATOR_H

#include "memory.h"
#include "register_file.h"

#include <cstdint>
#include <string>
#include <vector>

namespace riscv::sim {

struct CpuState {
    uint32_t pc = 0;
    uint32_t ir = 0;
    uint32_t mar = 0;
    uint32_t gar = 0;
    uint32_t rs1 = 0;
    uint32_t rs2 = 0;
    uint32_t imm = 0;
    uint32_t opcode = 0;
    uint32_t funct3 = 0;
    uint32_t funct7 = 0;
    int sc = 0;

    bool flag_p = false;
    bool flag_n = false;
    bool flag_z = true;

    bool halted = false;
    uint64_t total_cycles = 0;
    uint64_t instructions_executed = 0;

    std::string current_instruction = "N/A";
    std::string last_rtl = "IDLE";
    int32_t last_mem_write_addr = -1;
};

class RiscVSimulator {
public:
    RiscVSimulator();

    bool load_binary_file(const std::string& path, std::string& error_out);
    void load_memory_image(const std::vector<uint8_t>& image);
    void reset();

    // Executes a single RTL clock cycle (T0 -> T1 -> ... -> T7 -> T0)
    bool step_cycle();

    // Executes cycles until the current instruction completes (SC returns to 0)
    bool step_instruction();

    // Runs continuously until EBREAK/HALT or max_cycles limit
    uint64_t run(uint64_t max_cycles = 100000);

    const CpuState& state() const { return state_; }
    const RegisterFile& registers() const { return regs_; }
    const Memory& memory() const { return memory_; }

private:
    static uint32_t sign_extend(uint32_t value, int bits);
    static std::string decode_mnemonic(uint32_t opcode, uint32_t funct3, uint32_t funct7, uint32_t ir);

    void update_flags_signed(uint32_t a, uint32_t b);
    void update_flags_unsigned(uint32_t a, uint32_t b);
    void complete_instruction();

    Memory memory_;
    RegisterFile regs_;
    CpuState state_;
    uint32_t instr_pc_ = 0;
};

} // namespace riscv::sim

#endif // RISCV_SIMULATOR_H