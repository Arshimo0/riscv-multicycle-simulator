#ifndef RISCV_SIMULATOR_MEMORY_H
#define RISCV_SIMULATOR_MEMORY_H

#include <cstdint>
#include <vector>

namespace riscv::sim {

class Memory {
public:
    static constexpr uint32_t SIZE_BYTES = 65536; // 2^16 x 8-bit (64KB)

    Memory();

    uint8_t read_byte(uint32_t address) const;
    void write_byte(uint32_t address, uint8_t value);

    uint16_t read_half_word(uint32_t address) const;
    void write_half_word(uint32_t address, uint16_t value);

    uint32_t read_word(uint32_t address) const;
    void write_word(uint32_t address, uint32_t value);

    void load_image(const std::vector<uint8_t>& image);
    void clear();

    const std::vector<uint8_t>& raw() const { return data_; }

private:
    void check_bounds(uint32_t address, uint32_t width) const;
    std::vector<uint8_t> data_;
};

} // namespace riscv::sim

#endif // RISCV_SIMULATOR_MEMORY_H