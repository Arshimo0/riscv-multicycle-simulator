#include "assembler.h"
#include "utils.h"

#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    std::string input_path = "input.asm";
    std::string bin_path = "output.bin";
    std::string mc_path;

    if (argc >= 2) {
        input_path = argv[1];
    }
    if (argc >= 3) {
        bin_path = argv[2];
    }
    mc_path = (argc >= 4) ? argv[3] : riscv::asm_utils::output_filename(input_path);

    riscv::Assembler assembler;
    const auto result = assembler.assemble_file(input_path);

    if (!result.success) {
        std::cerr << "Assembly failed with " << result.errors.size() << " error(s):\n";
        for (const auto& err : result.errors) {
            std::cerr << "  " << err << "\n";
        }
        return 1;
    }

    if (!riscv::Assembler::write_mc_file(result, mc_path)) {
        std::cerr << "Failed to write listing file: " << mc_path << "\n";
        return 1;
    }
    if (!riscv::Assembler::write_bin_file(result, bin_path)) {
        std::cerr << "Failed to write binary image: " << bin_path << "\n";
        return 1;
    }

    std::cout << "Assembled " << result.listing.size() << " entries successfully.\n"
              << "  Listing: " << mc_path << "\n"
              << "  Binary : " << bin_path << " (" << result.memory.size() << " bytes)\n";
    return 0;
}