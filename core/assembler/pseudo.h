#ifndef RISCV_ASSEMBLER_PSEUDO_H
#define RISCV_ASSEMBLER_PSEUDO_H

#include <string>
#include <vector>

namespace riscv::asm_utils {

// Resolves both numeric (x0-x31) and ABI register names (zero, ra, sp, a0, ...).
// Returns -1 if the register name is invalid.
int resolve_register(const std::string& reg_name);

// Expands supported RISC-V pseudo-instructions (li, mv, neg, nop) into base RV32I ops.
std::vector<std::vector<std::string>> expand_pseudo(const std::vector<std::string>& tokens);

} // namespace riscv::asm_utils

#endif // RISCV_ASSEMBLER_PSEUDO_H