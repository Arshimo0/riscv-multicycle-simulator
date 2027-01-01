#ifndef RISCV_ASSEMBLER_ISA_TABLES_H
#define RISCV_ASSEMBLER_ISA_TABLES_H

#include <cstdint>
#include <string>
#include <unordered_map>

namespace riscv::isa {

enum class Format {
    R,
    I_ALU,
    I_LOAD,
    I_JALR,
    S,
    B,
    U,
    J,
    SYSTEM
};

struct InstructionSpec {
    Format format;
    uint32_t opcode;
    uint32_t funct3;
    uint32_t funct7;
};

inline const std::unordered_map<std::string, InstructionSpec>& get_isa_table() {
    static const std::unordered_map<std::string, InstructionSpec> kTable = {
        // R-type (RV32I)
        {"add",   {Format::R, 0x33, 0x0, 0x00}},
        {"sub",   {Format::R, 0x33, 0x0, 0x20}},
        {"sll",   {Format::R, 0x33, 0x1, 0x00}},
        {"slt",   {Format::R, 0x33, 0x2, 0x00}},
        {"sltu",  {Format::R, 0x33, 0x3, 0x00}},
        {"xor",   {Format::R, 0x33, 0x4, 0x00}},
        {"srl",   {Format::R, 0x33, 0x5, 0x00}},
        {"sra",   {Format::R, 0x33, 0x5, 0x20}},
        {"or",    {Format::R, 0x33, 0x6, 0x00}},
        {"and",   {Format::R, 0x33, 0x7, 0x00}},

        // R-type (M-extension)
        {"mul",   {Format::R, 0x33, 0x0, 0x01}},
        {"mulh",  {Format::R, 0x33, 0x1, 0x01}},
        {"div",   {Format::R, 0x33, 0x4, 0x01}},
        {"rem",   {Format::R, 0x33, 0x6, 0x01}},

        // I-type (ALU immediate)
        {"addi",  {Format::I_ALU, 0x13, 0x0, 0x00}},
        {"xori",  {Format::I_ALU, 0x13, 0x4, 0x00}},
        {"ori",   {Format::I_ALU, 0x13, 0x6, 0x00}},
        {"andi",  {Format::I_ALU, 0x13, 0x7, 0x00}},

        // I-type (Load)
        {"lb",    {Format::I_LOAD, 0x03, 0x0, 0x00}},
        {"lh",    {Format::I_LOAD, 0x03, 0x1, 0x00}},
        {"lw",    {Format::I_LOAD, 0x03, 0x2, 0x00}},
        {"lbu",   {Format::I_LOAD, 0x03, 0x4, 0x00}},
        {"lhu",   {Format::I_LOAD, 0x03, 0x5, 0x00}},

        // I-type (Jump register)
        {"jalr",  {Format::I_JALR, 0x67, 0x0, 0x00}},

        // S-type (Store)
        {"sb",    {Format::S, 0x23, 0x0, 0x00}},
        {"sh",    {Format::S, 0x23, 0x1, 0x00}},
        {"sw",    {Format::S, 0x23, 0x2, 0x00}},

        // B-type (Branch)
        {"beq",   {Format::B, 0x63, 0x0, 0x00}},
        {"bne",   {Format::B, 0x63, 0x1, 0x00}},
        {"blt",   {Format::B, 0x63, 0x4, 0x00}},
        {"bge",   {Format::B, 0x63, 0x5, 0x00}},
        {"bltu",  {Format::B, 0x63, 0x6, 0x00}},
        {"bgeu",  {Format::B, 0x63, 0x7, 0x00}},

        // U-type
        {"lui",   {Format::U, 0x37, 0x0, 0x00}},
        {"auipc", {Format::U, 0x17, 0x0, 0x00}},

        // J-type
        {"jal",   {Format::J, 0x6F, 0x0, 0x00}},

        // System
        {"ecall",  {Format::SYSTEM, 0x73, 0x0, 0x00}},
        {"ebreak", {Format::SYSTEM, 0x73, 0x0, 0x01}}
    };
    return kTable;
}

} // namespace riscv::isa

#endif // RISCV_ASSEMBLER_ISA_TABLES_H