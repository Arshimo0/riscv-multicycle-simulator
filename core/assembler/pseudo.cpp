#include "pseudo.h"
#include "utils.h"

#include <cctype>
#include <unordered_map>

namespace riscv::asm_utils {

int resolve_register(const std::string& reg_name) {
    const std::string name = to_lower(trim(reg_name));
    if (name.empty()) {
        return -1;
    }

    if (name[0] == 'x' && name.size() > 1) {
        for (std::size_t i = 1; i < name.size(); ++i) {
            if (std::isdigit(static_cast<unsigned char>(name[i])) == 0) {
                return -1;
            }
        }
        const int num = std::stoi(name.substr(1));
        return (num >= 0 && num <= 31) ? num : -1;
    }

    static const std::unordered_map<std::string, int> kAbiRegisters = {
        {"zero", 0}, {"ra", 1},  {"sp", 2},  {"gp", 3},
        {"tp", 4},   {"t0", 5},  {"t1", 6},  {"t2", 7},
        {"s0", 8},   {"fp", 8},  {"s1", 9},  {"a0", 10},
        {"a1", 11},  {"a2", 12}, {"a3", 13}, {"a4", 14},
        {"a5", 15},  {"a6", 16}, {"a7", 17}, {"s2", 18},
        {"s3", 19},  {"s4", 20}, {"s5", 21}, {"s6", 22},
        {"s7", 23},  {"s8", 24}, {"s9", 25}, {"s10", 26},
        {"s11", 27}, {"t3", 28}, {"t4", 29}, {"t5", 30},
        {"t6", 31}
    };

    const auto it = kAbiRegisters.find(name);
    return (it != kAbiRegisters.end()) ? it->second : -1;
}

std::vector<std::vector<std::string>> expand_pseudo(const std::vector<std::string>& tokens) {
    std::vector<std::vector<std::string>> expanded;
    if (tokens.empty()) {
        return expanded;
    }

    const std::string inst = to_lower(tokens[0]);

    if (inst == "li" && tokens.size() == 3) {
        const std::string& rd = tokens[1];
        const int32_t imm = parse_immediate(tokens[2]);
        if (imm >= -2048 && imm <= 2047) {
            expanded.push_back({"addi", rd, "zero", std::to_string(imm)});
        } else {
            const uint32_t uval = static_cast<uint32_t>(imm);
            int32_t lower = static_cast<int32_t>(uval & 0xFFFU);
            if (lower >= 2048) {
                lower -= 4096; // Sign-extend to [-2048, -1]
            }
            const uint32_t upper = ((uval - static_cast<uint32_t>(lower)) >> 12) & 0xFFFFFU;
            expanded.push_back({"lui", rd, std::to_string(upper)});
            if (lower != 0) {
                expanded.push_back({"addi", rd, rd, std::to_string(lower)});
            }
        }
    }
    else if (inst == "mv" && tokens.size() == 3) {
        expanded.push_back({"addi", tokens[1], tokens[2], "0"});
    } else if (inst == "neg" && tokens.size() == 3) {
        expanded.push_back({"sub", tokens[1], "zero", tokens[2]});
    } else if (inst == "nop") {
        expanded.push_back({"addi", "zero", "zero", "0"});
    } else {
        expanded.push_back(tokens);
    }

    return expanded;
}

} // namespace riscv::asm_utils