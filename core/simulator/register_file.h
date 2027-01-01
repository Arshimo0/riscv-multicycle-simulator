#ifndef RISCV_SIMULATOR_REGISTER_FILE_H
#define RISCV_SIMULATOR_REGISTER_FILE_H

#include <array>
#include <cstdint>

namespace riscv::sim {

class RegisterFile {
public:
    static constexpr std::size_t NUM_REGISTERS = 32; // x0 - x31

    RegisterFile();

    uint32_t read(std::size_t index) const;
    void write(std::size_t index, uint32_t value);
    void clear();

    const std::array<uint32_t, NUM_REGISTERS>& snapshot() const { return regs_; }

private:
    std::array<uint32_t, NUM_REGISTERS> regs_;
};

} // namespace riscv::sim

#endif // RISCV_SIMULATOR_REGISTER_FILE_H