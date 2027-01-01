#include "register_file.h"

#include <stdexcept>
#include <string>

namespace riscv::sim {

RegisterFile::RegisterFile() {
    clear();
}

uint32_t RegisterFile::read(std::size_t index) const {
    if (index >= NUM_REGISTERS) {
        throw std::out_of_range("Invalid register index: x" + std::to_string(index));
    }
    if (index == 0) {
        return 0; // x0 is hardwired to zero
    }
    return regs_[index];
}

void RegisterFile::write(std::size_t index, uint32_t value) {
    if (index >= NUM_REGISTERS) {
        throw std::out_of_range("Invalid register index: x" + std::to_string(index));
    }
    if (index == 0) {
        return; // Writes to x0 are silently ignored
    }
    regs_[index] = value;
}

void RegisterFile::clear() {
    regs_.fill(0);
}

} // namespace riscv::sim