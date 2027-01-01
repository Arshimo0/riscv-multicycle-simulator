#ifndef RISCV_ASSEMBLER_H
#define RISCV_ASSEMBLER_H

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace riscv {

struct MachineLine {
    uint32_t address;
    uint32_t word;
    std::string source;
    bool is_data = false;
    uint8_t byte_size = 4;
};

struct AssembleResult {
    bool success = true;
    std::vector<std::string> errors;
    std::vector<MachineLine> listing;
    std::unordered_map<std::string, uint32_t> symbols;
    std::vector<uint8_t> memory; // 64KB little-endian binary image
};

class Assembler {
public:
    static constexpr uint32_t MEMORY_SIZE = 65536; // 64KB

    AssembleResult assemble_lines(const std::vector<std::string>& lines) const;
    AssembleResult assemble_file(const std::string& input_path) const;

    static bool write_mc_file(const AssembleResult& result, const std::string& mc_path);
    static bool write_bin_file(const AssembleResult& result, const std::string& bin_path);

private:
    struct ParsedLine {
        std::size_t line_number = 0;
        std::string raw;
        std::string label;
        std::vector<std::string> tokens;
    };

    static ParsedLine parse_line(const std::string& raw_line, std::size_t line_number);
    static bool is_directive(const std::string& token);
    static uint32_t encode_instruction(const std::vector<std::string>& tokens,
                                       uint32_t pc,
                                       const std::unordered_map<std::string, uint32_t>& symbols);
};

} // namespace riscv

#endif // RISCV_ASSEMBLER_H