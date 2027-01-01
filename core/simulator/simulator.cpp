#include "simulator.h"

#include <fstream>
#include <limits>

namespace riscv::sim {

RiscVSimulator::RiscVSimulator() {
    reset();
}

void RiscVSimulator::reset() {
    memory_.clear();
    regs_.clear();
    state_ = CpuState{};
    instr_pc_ = 0;
}

bool RiscVSimulator::load_binary_file(const std::string& path, std::string& error_out) {
    std::ifstream fin(path, std::ios::binary | std::ios::ate);
    if (!fin.is_open()) {
        error_out = "Could not open binary file: " + path;
        return false;
    }

    const std::streamsize size = fin.tellg();
    if (size < 0) {
        error_out = "Failed to determine file size: " + path;
        return false;
    }

    fin.seekg(0, std::ios::beg);
    std::vector<uint8_t> buffer(static_cast<std::size_t>(size));
    if (size > 0 && !fin.read(reinterpret_cast<char*>(buffer.data()), size)) {
        error_out = "Failed to read binary file: " + path;
        return false;
    }

    load_memory_image(buffer);
    return true;
}

void RiscVSimulator::load_memory_image(const std::vector<uint8_t>& image) {
    reset();
    memory_.load_image(image);
    state_.last_rtl = "Program loaded into 64KB memory";
}

uint32_t RiscVSimulator::sign_extend(uint32_t value, int bits) {
    if (bits >= 32) {
        return value;
    }
    const uint32_t sign_bit = 1U << static_cast<uint32_t>(bits - 1);
    if ((value & sign_bit) != 0) {
        return value | (~((1U << static_cast<uint32_t>(bits)) - 1U));
    }
    return value;
}

std::string RiscVSimulator::decode_mnemonic(uint32_t opcode, uint32_t funct3, uint32_t funct7, uint32_t ir) {
    switch (opcode) {
        case 0x33: {
            if (funct7 == 0x01) {
                switch (funct3) {
                    case 0x0: return "MUL";
                    case 0x1: return "MULH";
                    case 0x4: return "DIV";
                    case 0x6: return "REM";
                    default:  return "M-EXT";
                }
            }
            switch (funct3) {
                case 0x0: return (funct7 == 0x20) ? "SUB" : "ADD";
                case 0x1: return "SLL";
                case 0x2: return "SLT";
                case 0x3: return "SLTU";
                case 0x4: return "XOR";
                case 0x5: return (funct7 == 0x20) ? "SRA" : "SRL";
                case 0x6: return "OR";
                case 0x7: return "AND";
                default:  return "R-TYPE";
            }
        }
        case 0x13: {
            switch (funct3) {
                case 0x0: return "ADDI";
                case 0x2: return "SLTI";
                case 0x3: return "SLTIU";
                case 0x4: return "XORI";
                case 0x6: return "ORI";
                case 0x7: return "ANDI";
                case 0x1: return "SLLI";
                case 0x5: return (((ir >> 25) & 0x7FU) == 0x20) ? "SRAI" : "SRLI";
                default:  return "I-ALU";
            }
        }
        case 0x03: {
            switch (funct3) {
                case 0x0: return "LB";
                case 0x1: return "LH";
                case 0x2: return "LW";
                case 0x4: return "LBU";
                case 0x5: return "LHU";
                default:  return "LOAD";
            }
        }
        case 0x67: return "JALR";
        case 0x23: {
            switch (funct3) {
                case 0x0: return "SB";
                case 0x1: return "SH";
                case 0x2: return "SW";
                default:  return "STORE";
            }
        }
        case 0x63: {
            switch (funct3) {
                case 0x0: return "BEQ";
                case 0x1: return "BNE";
                case 0x4: return "BLT";
                case 0x5: return "BGE";
                case 0x6: return "BLTU";
                case 0x7: return "BGEU";
                default:  return "BRANCH";
            }
        }
        case 0x37: return "LUI";
        case 0x17: return "AUIPC";
        case 0x6F: return "JAL";
        case 0x73: return (((ir >> 20) & 0xFFFU) == 1U) ? "EBREAK" : "ECALL";
        case 0x0F: return "FENCE";
        default:   return "UNKNOWN";
    }
}

void RiscVSimulator::update_flags_signed(uint32_t a, uint32_t b) {
    const int64_t diff = static_cast<int64_t>(static_cast<int32_t>(a)) -
                         static_cast<int64_t>(static_cast<int32_t>(b));
    state_.flag_z = (diff == 0);
    state_.flag_n = (diff < 0);
    state_.flag_p = (diff > 0);
}

void RiscVSimulator::update_flags_unsigned(uint32_t a, uint32_t b) {
    state_.flag_z = (a == b);
    state_.flag_n = (a < b);
    state_.flag_p = (a > b);
}

void RiscVSimulator::complete_instruction() {
    state_.instructions_executed++;
    state_.sc = 0;
}

bool RiscVSimulator::step_cycle() {
    if (state_.halted) {
        return false;
    }

    state_.last_mem_write_addr = -1;
    state_.total_cycles++;

    switch (state_.sc) {
        case 0: { // T0: MAR <- PC
            instr_pc_ = state_.pc;
            state_.mar = state_.pc;
            state_.last_rtl = "T0: MAR <- PC";
            state_.sc = 1;
            return true;
        }

        case 1: { // T1: IR <- M[MAR], PC <- PC + 4
            if (state_.mar + 3 >= Memory::SIZE_BYTES) {
                state_.halted = true;
                state_.current_instruction = "FAULT";
                state_.last_rtl = "T1: PC out of 64KB memory bounds -> HALT";
                state_.sc = 0;
                return false;
            }
            state_.ir = memory_.read_word(state_.mar);
            state_.pc += 4;
            state_.last_rtl = "T1: IR <- M[MAR], PC <- PC + 4";
            state_.sc = 2;
            return true;
        }

        case 2: { // T2: Decode Opcode, Funct3, Funct7
            if (state_.ir == 0x00000000U) {
                state_.halted = true;
                state_.current_instruction = "HALT";
                state_.last_rtl = "T2: Zero instruction word (0x00000000) -> HALT";
                state_.sc = 0;
                return false;
            }
            state_.opcode = state_.ir & 0x7FU;
            state_.funct3 = (state_.ir >> 12) & 0x07U;
            state_.funct7 = (state_.ir >> 25) & 0x7FU;
            state_.current_instruction = decode_mnemonic(state_.opcode, state_.funct3, state_.funct7, state_.ir);
            state_.last_rtl = "T2: OPCODE <- IR[6:0], FUNCT3 <- IR[14:12], FUNCT7 <- IR[31:25]";
            state_.sc = 3;
            return true;
        }

        case 3: { // T3: Immediate / Register Address Decode
            if (state_.opcode == 0x37 || state_.opcode == 0x17) { // U-type
                state_.imm = state_.ir & 0xFFFFF000U;
                state_.gar = (state_.ir >> 7) & 0x1FU;
                state_.last_rtl = "T3 (U): IMM[31:12] <- IR[31:12], GAR <- IR[11:7]";
                state_.sc = 4;
                return true;
            }
            if (state_.opcode == 0x6F) { // J-type
                state_.gar = (state_.ir >> 7) & 0x1FU;
                const uint32_t imm_19_12 = (state_.ir >> 12) & 0xFFU;
                const uint32_t imm_11    = (state_.ir >> 20) & 0x1U;
                const uint32_t imm_10_1  = (state_.ir >> 21) & 0x3FFU;
                const uint32_t imm_20    = (state_.ir >> 31) & 0x1U;
                const uint32_t raw_imm = (imm_20 << 20) | (imm_19_12 << 12) |
                                         (imm_11 << 11) | (imm_10_1 << 1);
                state_.imm = sign_extend(raw_imm, 21);
                state_.last_rtl = "T3 (J): GAR <- IR[11:7], IMM <- J-imm(IR)";
                state_.sc = 4;
                return true;
            }
            if (state_.opcode == 0x73) { // SYSTEM (ECALL/EBREAK)
                state_.imm = (state_.ir >> 20) & 0xFFFU;
                if (state_.imm == 1U) {
                    state_.halted = true;
                    state_.last_rtl = "T3 (SYS): EBREAK -> HALT, SC <- 0";
                } else {
                    state_.last_rtl = "T3 (SYS): ECALL, SC <- 0";
                }
                complete_instruction();
                return !state_.halted;
            }
            if (state_.opcode == 0x0F) { // FENCE
                state_.last_rtl = "T3 (SYS): FENCE (noop), SC <- 0";
                complete_instruction();
                return true;
            }
            if (state_.opcode == 0x33 || state_.opcode == 0x13 ||
                state_.opcode == 0x03 || state_.opcode == 0x67 ||
                state_.opcode == 0x23 || state_.opcode == 0x63) {
                state_.gar = (state_.ir >> 15) & 0x1FU; // rs1
                state_.last_rtl = "T3 (R|I|S|B): GAR <- IR[19:15]";
                state_.sc = 4;
                return true;
            }

            state_.halted = true;
            state_.last_rtl = "T3: Unsupported opcode -> HALT";
            state_.sc = 0;
            return false;
        }

        case 4: { // T4: Operand 1 Fetch / U & J Execute Stage 1
            if (state_.opcode == 0x37) { // LUI
                regs_.write(state_.gar, state_.imm);
                state_.last_rtl = "T4 (LUI): G[GAR] <- IMM, SC <- 0";
                complete_instruction();
                return true;
            }
            if (state_.opcode == 0x17) { // AUIPC
                state_.rs2 = state_.imm;
                state_.last_rtl = "T4 (AUIPC): RS2 <- IMM";
                state_.sc = 5;
                return true;
            }
            if (state_.opcode == 0x6F) { // JAL
                regs_.write(state_.gar, state_.pc); // PC is already instr_pc + 4
                state_.last_rtl = "T4 (JAL): G[GAR] <- PC + 4";
                state_.sc = 5;
                return true;
            }
            if (state_.opcode == 0x13 || state_.opcode == 0x03 || state_.opcode == 0x67) { // I-type
                state_.rs1 = regs_.read(state_.gar);
                state_.imm = sign_extend((state_.ir >> 20) & 0xFFFU, 12);
                state_.gar = (state_.ir >> 7) & 0x1FU; // rd
                state_.last_rtl = "T4 (I): RS1 <- G[GAR], IMM <- IR[31:20], GAR <- IR[11:7]";
                state_.sc = 5;
                return true;
            }

            // R, S, B types
            state_.rs1 = regs_.read(state_.gar);
            state_.gar = (state_.ir >> 20) & 0x1FU; // rs2
            state_.last_rtl = "T4 (R|S|B): RS1 <- G[GAR], GAR <- IR[24:20]";
            state_.sc = 5;
            return true;
        }

        case 5: { // T5: Operand 2 Fetch / I-ALU Execute / U & J Completion
            if (state_.opcode == 0x17) { // AUIPC
                regs_.write(state_.gar, instr_pc_ + state_.rs2);
                state_.last_rtl = "T5 (AUIPC): G[GAR] <- PC + RS2, SC <- 0";
                complete_instruction();
                return true;
            }
            if (state_.opcode == 0x6F) { // JAL
                state_.pc = instr_pc_ + state_.imm;
                state_.last_rtl = "T5 (JAL): PC <- PC + IMM, SC <- 0";
                complete_instruction();
                return true;
            }
            if (state_.opcode == 0x33) { // R-type
                state_.rs2 = regs_.read(state_.gar);
                state_.gar = (state_.ir >> 7) & 0x1FU; // rd
                state_.last_rtl = "T5 (R): RS2 <- G[GAR], GAR <- IR[11:7]";
                state_.sc = 6;
                return true;
            }
            if (state_.opcode == 0x23) { // S-type
                state_.rs2 = regs_.read(state_.gar);
                const uint32_t imm_11_5 = (state_.ir >> 25) & 0x7FU;
                const uint32_t imm_4_0  = (state_.ir >> 7) & 0x1FU;
                state_.imm = sign_extend((imm_11_5 << 5) | imm_4_0, 12);
                state_.last_rtl = "T5 (S): RS2 <- G[GAR], IMM <- S-imm(IR)";
                state_.sc = 6;
                return true;
            }
            if (state_.opcode == 0x63) { // B-type
                state_.rs2 = regs_.read(state_.gar);
                const uint32_t imm_11   = (state_.ir >> 7) & 0x1U;
                const uint32_t imm_4_1  = (state_.ir >> 8) & 0xFU;
                const uint32_t imm_10_5 = (state_.ir >> 25) & 0x3FU;
                const uint32_t imm_12   = (state_.ir >> 31) & 0x1U;
                const uint32_t raw_imm  = (imm_12 << 12) | (imm_11 << 11) |
                                          (imm_10_5 << 5) | (imm_4_1 << 1);
                state_.imm = sign_extend(raw_imm, 13);
                state_.last_rtl = "T5 (B): RS2 <- G[GAR], IMM <- B-imm(IR)";
                state_.sc = 6;
                return true;
            }
            if (state_.opcode == 0x13) { // I-ALU
                uint32_t result = 0;
                const uint32_t shamt = state_.imm & 0x1FU;
                switch (state_.funct3) {
                    case 0x0: result = state_.rs1 + state_.imm; break; // ADDI
                    case 0x2: result = (static_cast<int32_t>(state_.rs1) < static_cast<int32_t>(state_.imm)) ? 1U : 0U; break; // SLTI
                    case 0x3: result = (state_.rs1 < state_.imm) ? 1U : 0U; break; // SLTIU
                    case 0x4: result = state_.rs1 ^ state_.imm; break; // XORI
                    case 0x6: result = state_.rs1 | state_.imm; break; // ORI
                    case 0x7: result = state_.rs1 & state_.imm; break; // ANDI
                    case 0x1: result = state_.rs1 << shamt; break;     // SLLI
                    case 0x5:
                        if (((state_.ir >> 25) & 0x7FU) == 0x20) {
                            result = static_cast<uint32_t>(static_cast<int32_t>(state_.rs1) >> shamt); // SRAI
                        } else {
                            result = state_.rs1 >> shamt; // SRLI
                        }
                        break;
                    default: break;
                }
                regs_.write(state_.gar, result);
                state_.last_rtl = "T5 (" + state_.current_instruction + "): G[GAR] <- ALU(RS1, IMM), SC <- 0";
                complete_instruction();
                return true;
            }
            if (state_.opcode == 0x03) { // Load effective address
                state_.mar = state_.rs1 + state_.imm;
                state_.last_rtl = "T5 (LOAD): MAR <- RS1 + IMM";
                state_.sc = 6;
                return true;
            }
            if (state_.opcode == 0x67) { // JALR link
                regs_.write(state_.gar, state_.pc);
                state_.last_rtl = "T5 (JALR): G[GAR] <- PC + 4";
                state_.sc = 6;
                return true;
            }
            return false;
        }

        case 6: { // T6: R-type ALU / Load Read / JALR Jump / Store MAR / Branch Compare
            if (state_.opcode == 0x03) { // Load memory read
                uint32_t loaded = 0;
                switch (state_.funct3) {
                    case 0x0: loaded = sign_extend(memory_.read_byte(state_.mar), 8); break;       // LB
                    case 0x1: loaded = sign_extend(memory_.read_half_word(state_.mar), 16); break; // LH
                    case 0x2: loaded = memory_.read_word(state_.mar); break;                       // LW
                    case 0x4: loaded = memory_.read_byte(state_.mar); break;                       // LBU
                    case 0x5: loaded = memory_.read_half_word(state_.mar); break;                  // LHU
                    default: break;
                }
                regs_.write(state_.gar, loaded);
                state_.last_rtl = "T6 (" + state_.current_instruction + "): G[GAR] <- M[MAR], SC <- 0";
                complete_instruction();
                return true;
            }
            if (state_.opcode == 0x67) { // JALR target
                state_.pc = (state_.rs1 + state_.imm) & (~1U);
                state_.last_rtl = "T6 (JALR): PC <- (RS1 + IMM) & ~1, SC <- 0";
                complete_instruction();
                return true;
            }
            if (state_.opcode == 0x23) { // Store effective address
                state_.mar = state_.rs1 + state_.imm;
                state_.last_rtl = "T6 (STORE): MAR <- RS1 + IMM";
                state_.sc = 7;
                return true;
            }
            if (state_.opcode == 0x63) { // Branch comparison
                if (state_.funct3 == 0x6 || state_.funct3 == 0x7) {
                    update_flags_unsigned(state_.rs1, state_.rs2);
                    state_.last_rtl = "T6 (BRANCH): RS1 - RS2 (unsigned) -> P,N,Z";
                } else {
                    update_flags_signed(state_.rs1, state_.rs2);
                    state_.last_rtl = "T6 (BRANCH): RS1 - RS2 (signed) -> P,N,Z";
                }
                state_.sc = 7;
                return true;
            }
            if (state_.opcode == 0x33) { // R-type execution
                uint32_t result = 0;

                // Prioritize M-extension (funct7 == 0x01) before base RV32I funct3 checks
                if (state_.funct7 == 0x01) {
                    const int32_t s1 = static_cast<int32_t>(state_.rs1);
                    const int32_t s2 = static_cast<int32_t>(state_.rs2);
                    if (state_.funct3 == 0x0) { // MUL
                        result = static_cast<uint32_t>(static_cast<int64_t>(s1) * static_cast<int64_t>(s2));
                    } else if (state_.funct3 == 0x1) { // MULH
                        const int64_t prod = static_cast<int64_t>(s1) * static_cast<int64_t>(s2);
                        result = static_cast<uint32_t>((static_cast<uint64_t>(prod) >> 32) & 0xFFFFFFFFULL);
                    } else if (state_.funct3 == 0x4) { // DIV
                        if (s2 == 0) {
                            result = 0xFFFFFFFFU;
                        } else if (s1 == std::numeric_limits<int32_t>::min() && s2 == -1) {
                            result = static_cast<uint32_t>(s1);
                        } else {
                            result = static_cast<uint32_t>(s1 / s2);
                        }
                    } else if (state_.funct3 == 0x6) { // REM
                        if (s2 == 0) {
                            result = state_.rs1;
                        } else if (s1 == std::numeric_limits<int32_t>::min() && s2 == -1) {
                            result = 0;
                        } else {
                            result = static_cast<uint32_t>(s1 % s2);
                        }
                    }
                    regs_.write(state_.gar, result);
                    state_.last_rtl = "T6 (" + state_.current_instruction + "): G[GAR] <- ALU(RS1, RS2), SC <- 0";
                    complete_instruction();
                    return true;
                }

                // SLT and SLTU use T6 (compare) + T7 (write N flag) per RTL spec
                if (state_.funct3 == 0x2) {
                    update_flags_signed(state_.rs1, state_.rs2);
                    state_.last_rtl = "T6 (SLT): RS1 - RS2 (signed) -> P,N,Z";
                    state_.sc = 7;
                    return true;
                }
                if (state_.funct3 == 0x3) {
                    update_flags_unsigned(state_.rs1, state_.rs2);
                    state_.last_rtl = "T6 (SLTU): RS1 - RS2 (unsigned) -> P,N,Z";
                    state_.sc = 7;
                    return true;
                }

                const uint32_t shamt = state_.rs2 & 0x1FU;
                switch (state_.funct3) {
                    case 0x0: result = (state_.funct7 == 0x20) ? (state_.rs1 - state_.rs2) : (state_.rs1 + state_.rs2); break;
                    case 0x1: result = state_.rs1 << shamt; break;
                    case 0x4: result = state_.rs1 ^ state_.rs2; break;
                    case 0x5:
                        result = (state_.funct7 == 0x20)
                            ? static_cast<uint32_t>(static_cast<int32_t>(state_.rs1) >> shamt)
                            : (state_.rs1 >> shamt);
                        break;
                    case 0x6: result = state_.rs1 | state_.rs2; break;
                    case 0x7: result = state_.rs1 & state_.rs2; break;
                    default: break;
                }
                regs_.write(state_.gar, result);
                state_.last_rtl = "T6 (" + state_.current_instruction + "): G[GAR] <- ALU(RS1, RS2), SC <- 0";
                complete_instruction();
                return true;
            }
            return false;
        }

        case 7: { // T7: SLT/SLTU Writeback, Store Write, Branch PC Update
            if (state_.opcode == 0x33) { // SLT / SLTU
                regs_.write(state_.gar, state_.flag_n ? 1U : 0U);
                state_.last_rtl = "T7 (" + state_.current_instruction + "): G[GAR] <- N, SC <- 0";
                complete_instruction();
                return true;
            }
            if (state_.opcode == 0x23) { // Store memory write
                switch (state_.funct3) {
                    case 0x0: memory_.write_byte(state_.mar, static_cast<uint8_t>(state_.rs2 & 0xFFU)); break;
                    case 0x1: memory_.write_half_word(state_.mar, static_cast<uint16_t>(state_.rs2 & 0xFFFFU)); break;
                    case 0x2: memory_.write_word(state_.mar, state_.rs2); break;
                    default: break;
                }
                state_.last_mem_write_addr = static_cast<int32_t>(state_.mar);
                state_.last_rtl = "T7 (" + state_.current_instruction + "): M[MAR] <- RS2, SC <- 0";
                complete_instruction();
                return true;
            }
            if (state_.opcode == 0x63) { // Conditional branch
                bool taken = false;
                switch (state_.funct3) {
                    case 0x0: taken = state_.flag_z; break;                      // BEQ
                    case 0x1: taken = !state_.flag_z; break;                     // BNE
                    case 0x4: taken = state_.flag_n; break;                      // BLT
                    case 0x5: taken = state_.flag_z || state_.flag_p; break;     // BGE
                    case 0x6: taken = state_.flag_n; break;                      // BLTU
                    case 0x7: taken = state_.flag_z || state_.flag_p; break;     // BGEU
                    default: break;
                }
                if (taken) {
                    state_.pc = instr_pc_ + state_.imm;
                    state_.last_rtl = "T7 (" + state_.current_instruction + "): Taken -> PC <- PC + IMM, SC <- 0";
                } else {
                    state_.last_rtl = "T7 (" + state_.current_instruction + "): Not taken, SC <- 0";
                }
                complete_instruction();
                return true;
            }
            return false;
        }

        default:
            state_.sc = 0;
            return false;
    }
}

bool RiscVSimulator::step_instruction() {
    if (state_.halted) {
        return false;
    }
    int guard = 0;
    do {
        if (!step_cycle()) {
            return false;
        }
        guard++;
    } while (state_.sc != 0 && !state_.halted && guard < 16);
    return true;
}

uint64_t RiscVSimulator::run(uint64_t max_cycles) {
    uint64_t ran = 0;
    while (!state_.halted && ran < max_cycles) {
        if (!step_cycle()) {
            break;
        }
        ran++;
    }
    return ran;
}

} // namespace riscv::sim