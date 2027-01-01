#ifndef RISCV_ASSEMBLER_UTILS_H
#define RISCV_ASSEMBLER_UTILS_H

#include <cstdint>
#include <string>

namespace riscv::asm_utils {

constexpr uint32_t MAX_MEMORY_ADDRESS = 0xFFFF; // 64KB memory space

std::string trim(const std::string& str);
std::string to_lower(const std::string& str);
std::string output_filename(const std::string& input_path);

std::string dec_to_bin(int32_t num, int bits);
std::string dec_to_hex(uint64_t num, std::size_t min_width = 1);
std::string bin_to_hex(const std::string& binary);
int32_t hex_to_dec(const std::string& hex);

bool is_valid_number(const std::string& str, int base);
int32_t parse_immediate(const std::string& token);

bool split_offset_operand(const std::string& operand,
                          std::string& out_base_reg,
                          std::string& out_offset);

void check_address(uint32_t addr);

} // namespace riscv::asm_utils

#endif // RISCV_ASSEMBLER_UTILS_H