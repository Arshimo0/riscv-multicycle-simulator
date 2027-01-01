#include "assembler.h"
#include "isa_tables.h"
#include "pseudo.h"
#include "utils.h"

#include <fstream>
#include <sstream>
#include <stdexcept>

namespace riscv {

namespace {

int require_register(const std::string& token) {
    const int reg = asm_utils::resolve_register(token);
    if (reg < 0) {
        throw std::invalid_argument("Invalid register: '" + token + "'");
    }
    return reg;
}

void check_signed_range(int32_t value, int32_t min_val, int32_t max_val, const std::string& label) {
    if (value < min_val || value > max_val) {
        throw std::out_of_range(label + " out of range: " + std::to_string(value));
    }
}

void write_little_endian(std::vector<uint8_t>& mem, uint32_t addr, uint32_t value, uint8_t size) {
    if (addr + size > mem.size()) {
        throw std::out_of_range("Memory write exceeds 64KB limit at 0x" + asm_utils::dec_to_hex(addr, 8));
    }
    for (uint8_t i = 0; i < size; ++i) {
        mem[addr + i] = static_cast<uint8_t>((value >> (8U * i)) & 0xFFU);
    }
}

int32_t resolve_branch_or_jump_offset(const std::string& target,
                                      uint32_t pc,
                                      const std::unordered_map<std::string, uint32_t>& symbols) {
    const auto it = symbols.find(target);
    if (it != symbols.end()) {
        return static_cast<int32_t>(it->second) - static_cast<int32_t>(pc);
    }
    return asm_utils::parse_immediate(target);
}

} // namespace

Assembler::ParsedLine Assembler::parse_line(const std::string& raw_line, std::size_t line_number) {
    ParsedLine parsed;
    parsed.line_number = line_number;
    parsed.raw = asm_utils::trim(raw_line);

    std::string cleaned = raw_line;
    const auto comment_pos = cleaned.find('#');
    if (comment_pos != std::string::npos) {
        cleaned.erase(comment_pos);
    }
    cleaned = asm_utils::trim(cleaned);
    if (cleaned.empty()) {
        return parsed;
    }

    const auto colon_pos = cleaned.find(':');
    if (colon_pos != std::string::npos) {
        parsed.label = asm_utils::trim(cleaned.substr(0, colon_pos));
        cleaned = asm_utils::trim(cleaned.substr(colon_pos + 1));
    }

    std::string current;
    for (char c : cleaned) {
        if (c == ' ' || c == '\t' || c == ',') {
            if (!current.empty()) {
                parsed.tokens.push_back(current);
                current.clear();
            }
        } else {
            current.push_back(c);
        }
    }
    if (!current.empty()) {
        parsed.tokens.push_back(current);
    }

    // Merge detached "(reg)" onto preceding offset token if user wrote "4 (x2)"
    std::vector<std::string> normalized;
    for (const auto& tok : parsed.tokens) {
        if (!tok.empty() && tok[0] == '(' && !normalized.empty()) {
            normalized.back() += tok;
        } else {
            normalized.push_back(tok);
        }
    }
    parsed.tokens = std::move(normalized);
    return parsed;
}

bool Assembler::is_directive(const std::string& token) {
    const std::string lower = asm_utils::to_lower(token);
    return lower == ".org" || lower == ".align" ||
           lower == ".word" || lower == ".half" || lower == ".byte" ||
           lower == ".text" || lower == ".data";
}

uint32_t Assembler::encode_instruction(const std::vector<std::string>& tokens,
                                       uint32_t pc,
                                       const std::unordered_map<std::string, uint32_t>& symbols) {
    const std::string mnemonic = asm_utils::to_lower(tokens[0]);
    const auto& table = isa::get_isa_table();
    const auto it = table.find(mnemonic);
    if (it == table.end()) {
        throw std::invalid_argument("Unknown instruction: '" + tokens[0] + "'");
    }

    const isa::InstructionSpec& spec = it->second;

    switch (spec.format) {
        case isa::Format::R: {
            if (tokens.size() != 4) {
                throw std::invalid_argument(mnemonic + " expects 3 operands: rd, rs1, rs2");
            }
            const uint32_t rd  = static_cast<uint32_t>(require_register(tokens[1]));
            const uint32_t rs1 = static_cast<uint32_t>(require_register(tokens[2]));
            const uint32_t rs2 = static_cast<uint32_t>(require_register(tokens[3]));
            return (spec.funct7 << 25) | (rs2 << 20) | (rs1 << 15) |
                   (spec.funct3 << 12) | (rd << 7) | spec.opcode;
        }

        case isa::Format::I_ALU: {
            if (tokens.size() != 4) {
                throw std::invalid_argument(mnemonic + " expects 3 operands: rd, rs1, imm");
            }
            const uint32_t rd  = static_cast<uint32_t>(require_register(tokens[1]));
            const uint32_t rs1 = static_cast<uint32_t>(require_register(tokens[2]));
            const int32_t imm  = asm_utils::parse_immediate(tokens[3]);
            check_signed_range(imm, -2048, 2047, "I-type immediate");
            const uint32_t imm12 = static_cast<uint32_t>(imm) & 0xFFFU;
            return (imm12 << 20) | (rs1 << 15) | (spec.funct3 << 12) | (rd << 7) | spec.opcode;
        }

        case isa::Format::I_LOAD: {
            if (tokens.size() != 3) {
                throw std::invalid_argument(mnemonic + " expects 2 operands: rd, offset(rs1)");
            }
            std::string base_reg, offset_str;
            if (!asm_utils::split_offset_operand(tokens[2], base_reg, offset_str)) {
                throw std::invalid_argument("Invalid memory operand: '" + tokens[2] + "'");
            }
            const uint32_t rd  = static_cast<uint32_t>(require_register(tokens[1]));
            const uint32_t rs1 = static_cast<uint32_t>(require_register(base_reg));
            const int32_t imm  = asm_utils::parse_immediate(offset_str);
            check_signed_range(imm, -2048, 2047, "Load offset");
            const uint32_t imm12 = static_cast<uint32_t>(imm) & 0xFFFU;
            return (imm12 << 20) | (rs1 << 15) | (spec.funct3 << 12) | (rd << 7) | spec.opcode;
        }

        case isa::Format::I_JALR: {
            uint32_t rd = 0;
            uint32_t rs1 = 0;
            int32_t imm = 0;
            if (tokens.size() == 4) {
                rd  = static_cast<uint32_t>(require_register(tokens[1]));
                rs1 = static_cast<uint32_t>(require_register(tokens[2]));
                imm = asm_utils::parse_immediate(tokens[3]);
            } else if (tokens.size() == 3) {
                std::string base_reg, offset_str;
                if (!asm_utils::split_offset_operand(tokens[2], base_reg, offset_str)) {
                    throw std::invalid_argument("Invalid jalr operand: '" + tokens[2] + "'");
                }
                rd  = static_cast<uint32_t>(require_register(tokens[1]));
                rs1 = static_cast<uint32_t>(require_register(base_reg));
                imm = asm_utils::parse_immediate(offset_str);
            } else {
                throw std::invalid_argument("jalr expects 'rd, rs1, imm' or 'rd, imm(rs1)'");
            }
            check_signed_range(imm, -2048, 2047, "JALR offset");
            const uint32_t imm12 = static_cast<uint32_t>(imm) & 0xFFFU;
            return (imm12 << 20) | (rs1 << 15) | (spec.funct3 << 12) | (rd << 7) | spec.opcode;
        }

        case isa::Format::S: {
            if (tokens.size() != 3) {
                throw std::invalid_argument(mnemonic + " expects 2 operands: rs2, offset(rs1)");
            }
            std::string base_reg, offset_str;
            if (!asm_utils::split_offset_operand(tokens[2], base_reg, offset_str)) {
                throw std::invalid_argument("Invalid memory operand: '" + tokens[2] + "'");
            }
            const uint32_t rs2 = static_cast<uint32_t>(require_register(tokens[1]));
            const uint32_t rs1 = static_cast<uint32_t>(require_register(base_reg));
            const int32_t imm  = asm_utils::parse_immediate(offset_str);
            check_signed_range(imm, -2048, 2047, "Store offset");
            const uint32_t u = static_cast<uint32_t>(imm) & 0xFFFU;
            const uint32_t imm_11_5 = (u >> 5) & 0x7FU;
            const uint32_t imm_4_0  = u & 0x1FU;
            return (imm_11_5 << 25) | (rs2 << 20) | (rs1 << 15) |
                   (spec.funct3 << 12) | (imm_4_0 << 7) | spec.opcode;
        }

        case isa::Format::B: {
            if (tokens.size() != 4) {
                throw std::invalid_argument(mnemonic + " expects 3 operands: rs1, rs2, label/offset");
            }
            const uint32_t rs1 = static_cast<uint32_t>(require_register(tokens[1]));
            const uint32_t rs2 = static_cast<uint32_t>(require_register(tokens[2]));
            const int32_t offset = resolve_branch_or_jump_offset(tokens[3], pc, symbols);
            check_signed_range(offset, -4096, 4094, "Branch offset");
            if ((offset & 1) != 0) {
                throw std::invalid_argument("Branch offset must be 2-byte aligned");
            }
            const uint32_t u = static_cast<uint32_t>(offset);
            const uint32_t bit12    = (u >> 12) & 0x1U;
            const uint32_t bits10_5 = (u >> 5) & 0x3FU;
            const uint32_t bits4_1  = (u >> 1) & 0xFU;
            const uint32_t bit11    = (u >> 11) & 0x1U;
            return (bit12 << 31) | (bits10_5 << 25) | (rs2 << 20) | (rs1 << 15) |
                   (spec.funct3 << 12) | (bits4_1 << 8) | (bit11 << 7) | spec.opcode;
        }

        case isa::Format::U: {
            if (tokens.size() != 3) {
                throw std::invalid_argument(mnemonic + " expects 2 operands: rd, imm20");
            }
            const uint32_t rd  = static_cast<uint32_t>(require_register(tokens[1]));
            const int32_t imm  = asm_utils::parse_immediate(tokens[2]);
            if (imm < 0 || imm > 0xFFFFF) {
                throw std::out_of_range("U-type immediate must be in [0, 0xFFFFF]");
            }
            return (static_cast<uint32_t>(imm) << 12) | (rd << 7) | spec.opcode;
        }

        case isa::Format::J: {
            if (tokens.size() != 3) {
                throw std::invalid_argument(mnemonic + " expects 2 operands: rd, label/offset");
            }
            const uint32_t rd = static_cast<uint32_t>(require_register(tokens[1]));
            const int32_t offset = resolve_branch_or_jump_offset(tokens[2], pc, symbols);
            check_signed_range(offset, -1048576, 1048574, "JAL offset");
            if ((offset & 1) != 0) {
                throw std::invalid_argument("JAL offset must be 2-byte aligned");
            }
            const uint32_t u = static_cast<uint32_t>(offset);
            const uint32_t bit20     = (u >> 20) & 0x1U;
            const uint32_t bits10_1  = (u >> 1) & 0x3FFU;
            const uint32_t bit11     = (u >> 11) & 0x1U;
            const uint32_t bits19_12 = (u >> 12) & 0xFFU;
            return (bit20 << 31) | (bits10_1 << 21) | (bit11 << 20) |
                   (bits19_12 << 12) | (rd << 7) | spec.opcode;
        }

        case isa::Format::SYSTEM: {
            return (spec.funct7 << 20) | spec.opcode;
        }
    }

    throw std::logic_error("Unhandled instruction format");
}

AssembleResult Assembler::assemble_lines(const std::vector<std::string>& lines) const {
    AssembleResult result;
    result.memory.assign(MEMORY_SIZE, 0);

    std::vector<ParsedLine> parsed_lines;
    parsed_lines.reserve(lines.size());
    for (std::size_t i = 0; i < lines.size(); ++i) {
        parsed_lines.push_back(parse_line(lines[i], i + 1));
    }

    // Pass 1: Build symbol table and calculate addresses
    uint32_t address = 0;
    for (const auto& pl : parsed_lines) {
        try {
            if (!pl.label.empty()) {
                if (result.symbols.count(pl.label) > 0) {
                    throw std::invalid_argument("Duplicate label: '" + pl.label + "'");
                }
                result.symbols[pl.label] = address;
            }
            if (pl.tokens.empty()) {
                continue;
            }

            const std::string cmd = asm_utils::to_lower(pl.tokens[0]);
            if (is_directive(cmd)) {
                if (cmd == ".org") {
                    if (pl.tokens.size() != 2) {
                        throw std::invalid_argument(".org expects an address");
                    }
                    address = static_cast<uint32_t>(asm_utils::parse_immediate(pl.tokens[1]));
                    asm_utils::check_address(address);
                } else if (cmd == ".align") {
                    if (pl.tokens.size() != 2) {
                        throw std::invalid_argument(".align expects a power-of-2 exponent");
                    }
                    const int32_t pow2 = asm_utils::parse_immediate(pl.tokens[1]);
                    if (pow2 < 0 || pow2 > 15) {
                        throw std::out_of_range(".align value out of range");
                    }
                    const uint32_t align_val = 1U << static_cast<uint32_t>(pow2);
                    if (address % align_val != 0) {
                        address += align_val - (address % align_val);
                    }
                    asm_utils::check_address(address);
                } else if (cmd == ".word") {
                    address += static_cast<uint32_t>((pl.tokens.size() - 1) * 4);
                } else if (cmd == ".half") {
                    address += static_cast<uint32_t>((pl.tokens.size() - 1) * 2);
                } else if (cmd == ".byte") {
                    address += static_cast<uint32_t>(pl.tokens.size() - 1);
                }
                continue;
            }

            const auto expanded = asm_utils::expand_pseudo(pl.tokens);
            address += static_cast<uint32_t>(expanded.size() * 4);
            if (address > MEMORY_SIZE) {
                throw std::out_of_range("Program exceeds 64KB memory limit");
            }
        } catch (const std::exception& e) {
            result.success = false;
            result.errors.push_back("Line " + std::to_string(pl.line_number) + ": " + e.what());
        }
    }

    if (!result.success) {
        return result;
    }

    // Pass 2: Encode instructions and emit data directives
    address = 0;
    for (const auto& pl : parsed_lines) {
        if (pl.tokens.empty()) {
            continue;
        }

        try {
            const std::string cmd = asm_utils::to_lower(pl.tokens[0]);
            if (is_directive(cmd)) {
                if (cmd == ".org") {
                    address = static_cast<uint32_t>(asm_utils::parse_immediate(pl.tokens[1]));
                } else if (cmd == ".align") {
                    const uint32_t align_val = 1U << static_cast<uint32_t>(asm_utils::parse_immediate(pl.tokens[1]));
                    if (address % align_val != 0) {
                        address += align_val - (address % align_val);
                    }
                } else if (cmd == ".word" || cmd == ".half" || cmd == ".byte") {
                    const uint8_t size = (cmd == ".word") ? 4 : (cmd == ".half" ? 2 : 1);
                    for (std::size_t i = 1; i < pl.tokens.size(); ++i) {
                        const uint32_t val = static_cast<uint32_t>(asm_utils::parse_immediate(pl.tokens[i]));
                        write_little_endian(result.memory, address, val, size);
                        result.listing.push_back({address, val, pl.raw, true, size});
                        address += size;
                    }
                }
                continue;
            }

            const auto expanded = asm_utils::expand_pseudo(pl.tokens);
            for (const auto& inst_tokens : expanded) {
                const uint32_t word = encode_instruction(inst_tokens, address, result.symbols);
                write_little_endian(result.memory, address, word, 4);
                result.listing.push_back({address, word, pl.raw, false, 4});
                address += 4;
            }
        } catch (const std::exception& e) {
            result.success = false;
            result.errors.push_back("Line " + std::to_string(pl.line_number) + ": " + e.what());
        }
    }

    return result;
}

AssembleResult Assembler::assemble_file(const std::string& input_path) const {
    std::ifstream fin(input_path);
    if (!fin.is_open()) {
        AssembleResult failed;
        failed.success = false;
        failed.errors.push_back("Unable to open input file: " + input_path);
        return failed;
    }

    std::vector<std::string> lines;
    std::string line;
    while (std::getline(fin, line)) {
        lines.push_back(line);
    }
    return assemble_lines(lines);
}

bool Assembler::write_mc_file(const AssembleResult& result, const std::string& mc_path) {
    std::ofstream fout(mc_path);
    if (!fout.is_open()) {
        return false;
    }
    for (const auto& item : result.listing) {
        const std::size_t hex_width = static_cast<std::size_t>(item.byte_size) * 2;
        const uint32_t masked = (item.byte_size == 4)
            ? item.word
            : (item.byte_size == 2 ? (item.word & 0xFFFFU) : (item.word & 0xFFU));
        fout << "0x" << asm_utils::dec_to_hex(item.address, 8)
             << " 0x" << asm_utils::dec_to_hex(masked, hex_width)
             << "  " << item.source << "\n";
    }
    return true;
}

bool Assembler::write_bin_file(const AssembleResult& result, const std::string& bin_path) {
    std::ofstream fout(bin_path, std::ios::binary);
    if (!fout.is_open()) {
        return false;
    }
    fout.write(reinterpret_cast<const char*>(result.memory.data()),
               static_cast<std::streamsize>(result.memory.size()));
    return fout.good();
}

} // namespace riscv