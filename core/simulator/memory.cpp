#include "memory.h"

#include <algorithm>
#include <sstream>
#include <stdexcept>

namespace riscv::sim {

Memory::Memory() : data_(SIZE_BYTES, 0) {}

void Memory::check_bounds(uint32_t address, uint32_t width) const {
    if (address >= SIZE_BYTES || width > SIZE_BYTES - address) {
        std::ostringstream oss;
        oss << "Memory access out of bounds at 0x" << std::hex << address
            << " (width=" << std::dec << width << ")";
        throw std::out_of_range(oss.str());
    }
}

uint8_t Memory::read_byte(uint32_t address) const {
    check_bounds(address, 1);
    return data_[address];
}

void Memory::write_byte(uint32_t address, uint8_t value) {
    check_bounds(address, 1);
    data_[address] = value;
}

uint16_t Memory::read_half_word(uint32_t address) const {
    check_bounds(address, 2);
    return static_cast<uint16_t>(data_[address]) |
           (static_cast<uint16_t>(data_[address + 1]) << 8U);
}

void Memory::write_half_word(uint32_t address, uint16_t value) {
    check_bounds(address, 2);
    data_[address]     = static_cast<uint8_t>(value & 0xFFU);
    data_[address + 1] = static_cast<uint8_t>((value >> 8U) & 0xFFU);
}

uint32_t Memory::read_word(uint32_t address) const {
    check_bounds(address, 4);
    // Little-endian (RISC-V standard)
    return static_cast<uint32_t>(data_[address]) |
           (static_cast<uint32_t>(data_[address + 1]) << 8U) |
           (static_cast<uint32_t>(data_[address + 2]) << 16U) |
           (static_cast<uint32_t>(data_[address + 3]) << 24U);
}

void Memory::write_word(uint32_t address, uint32_t value) {
    check_bounds(address, 4);
    data_[address]     = static_cast<uint8_t>(value & 0xFFU);
    data_[address + 1] = static_cast<uint8_t>((value >> 8U) & 0xFFU);
    data_[address + 2] = static_cast<uint8_t>((value >> 16U) & 0xFFU);
    data_[address + 3] = static_cast<uint8_t>((value >> 24U) & 0xFFU);
}

void Memory::load_image(const std::vector<uint8_t>& image) {
    clear();
    const std::size_t copy_len = std::min<std::size_t>(image.size(), SIZE_BYTES);
    std::copy_n(image.begin(), copy_len, data_.begin());
}

void Memory::clear() {
    std::fill(data_.begin(), data_.end(), 0);
}

} // namespace riscv::sim