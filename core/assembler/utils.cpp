#include "utils.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace riscv::asm_utils {

std::string trim(const std::string& str) {
    const auto first = std::find_if_not(str.begin(), str.end(), [](unsigned char c) {
        return std::isspace(c) != 0;
    });
    if (first == str.end()) {
        return "";
    }
    const auto last = std::find_if_not(str.rbegin(), str.rend(), [](unsigned char c) {
        return std::isspace(c) != 0;
    }).base();
    return std::string(first, last);
}

std::string to_lower(const std::string& str) {
    std::string out = str;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

std::string output_filename(const std::string& input_path) {
    const auto dot_pos = input_path.find_last_of('.');
    if (dot_pos == std::string::npos) {
        return input_path + ".mc";
    }
    return input_path.substr(0, dot_pos) + ".mc";
}

std::string dec_to_bin(int32_t num, int bits) {
    if (bits <= 0 || bits > 32) {
        throw std::invalid_argument("Bit width must be between 1 and 32.");
    }
    const uint32_t uval = static_cast<uint32_t>(num);
    std::string result;
    result.reserve(static_cast<std::size_t>(bits));
    for (int i = bits - 1; i >= 0; --i) {
        result.push_back(((uval >> i) & 1U) ? '1' : '0');
    }
    return result;
}

std::string dec_to_hex(uint64_t num, std::size_t min_width) {
    static constexpr char kHexDigits[] = "0123456789ABCDEF";
    std::string result;
    if (num == 0) {
        result = "0";
    } else {
        while (num > 0) {
            result.push_back(kHexDigits[num & 0xFULL]);
            num >>= 4U;
        }
        std::reverse(result.begin(), result.end());
    }
    if (result.size() < min_width) {
        result.insert(0, min_width - result.size(), '0');
    }
    return result;
}

std::string bin_to_hex(const std::string& binary) {
    static constexpr char kHexDigits[] = "0123456789ABCDEF";
    if (binary.empty()) {
        return "0";
    }
    const std::size_t pad = (4 - (binary.size() % 4)) % 4;
    const std::string padded = std::string(pad, '0') + binary;

    std::string hex;
    hex.reserve(padded.size() / 4);
    for (std::size_t i = 0; i < padded.size(); i += 4) {
        uint8_t nibble = 0;
        for (std::size_t j = 0; j < 4; ++j) {
            const char c = padded[i + j];
            if (c != '0' && c != '1') {
                throw std::invalid_argument("Invalid binary character in bin_to_hex.");
            }
            nibble = static_cast<uint8_t>((nibble << 1U) | (c == '1' ? 1U : 0U));
        }
        hex.push_back(kHexDigits[nibble]);
    }
    return hex;
}

int32_t hex_to_dec(const std::string& hex) {
    std::string cleaned = trim(hex);
    if (cleaned.size() >= 2 && cleaned[0] == '0' &&
        (cleaned[1] == 'x' || cleaned[1] == 'X')) {
        cleaned.erase(0, 2);
    }
    if (cleaned.empty() || !is_valid_number(cleaned, 16)) {
        throw std::invalid_argument("Invalid hexadecimal value: " + hex);
    }
    return static_cast<int32_t>(std::stoll(cleaned, nullptr, 16));
}

bool is_valid_number(const std::string& str, int base) {
    if (str.empty()) {
        return false;
    }
    std::size_t start = 0;
    if (str[0] == '-' || str[0] == '+') {
        if (str.size() == 1) {
            return false;
        }
        start = 1;
    }

    for (std::size_t i = start; i < str.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(str[i]);
        if (base == 2) {
            if (c != '0' && c != '1') return false;
        } else if (base == 10) {
            if (std::isdigit(c) == 0) return false;
        } else if (base == 16) {
            if (std::isxdigit(c) == 0) return false;
        } else {
            return false;
        }
    }
    return true;
}

int32_t parse_immediate(const std::string& token) {
    std::string s = trim(token);
    if (s.empty()) {
        throw std::invalid_argument("Empty immediate operand.");
    }

    bool negative = false;
    if (s[0] == '-') {
        negative = true;
        s.erase(0, 1);
    } else if (s[0] == '+') {
        s.erase(0, 1);
    }

    int base = 10;
    if (s.size() >= 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base = 16;
        s.erase(0, 2);
    } else if (s.size() >= 2 && s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) {
        base = 2;
        s.erase(0, 2);
    }

    if (!is_valid_number(s, base)) {
        throw std::invalid_argument("Invalid immediate value: " + token);
    }

    long long value = std::stoll(s, nullptr, base);
    if (negative) {
        value = -value;
    }
    return static_cast<int32_t>(value);
}

bool split_offset_operand(const std::string& operand,
                          std::string& out_base_reg,
                          std::string& out_offset) {
    const auto open_pos = operand.find('(');
    const auto close_pos = operand.find(')');
    if (open_pos == std::string::npos || close_pos == std::string::npos ||
        close_pos <= open_pos + 1) {
        return false;
    }
    out_offset = trim(operand.substr(0, open_pos));
    out_base_reg = trim(operand.substr(open_pos + 1, close_pos - open_pos - 1));
    if (out_offset.empty()) {
        out_offset = "0";
    }
    return !out_base_reg.empty();
}

void check_address(uint32_t addr) {
    if (addr > MAX_MEMORY_ADDRESS) {
        throw std::out_of_range("Address out of range (exceeds 64KB memory limit).");
    }
}

} // namespace riscv::asm_utils