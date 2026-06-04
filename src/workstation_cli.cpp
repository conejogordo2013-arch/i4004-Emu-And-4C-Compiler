#include "assembler.hpp"
#include "cpu.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace i4004;

namespace {

std::string read_file(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot open " + path);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::vector<uint8_t> read_hex(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot open " + path);
    std::vector<uint8_t> out;
    std::string tok;
    while (in >> tok) out.push_back(static_cast<uint8_t>(std::stoul(tok, nullptr, 16) & 0xff));
    return out;
}

void write_text(const std::string& path, const std::string& text) {
    std::ofstream out(path);
    if (!out) throw std::runtime_error("cannot write " + path);
    out << text;
}

void usage() {
    std::cerr << "usage:\n"
              << "  i4004ws asm <input.asm> <out-prefix>\n"
              << "  i4004ws dis <input.hex>\n"
              << "  i4004ws run <input.hex> [max-steps]\n";
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) { usage(); return 2; }
    try {
        const std::string cmd = argv[1];
        if (cmd == "asm") {
            if (argc < 4) { usage(); return 2; }
            const AssemblyResult result = assemble_source(read_file(argv[2]));
            const std::string prefix = argv[3];
            write_text(prefix + ".hex", bytes_to_hex(result.bytes));
            write_text(prefix + ".lst", [&] {
                std::ostringstream out;
                for (const std::string& row : result.listing) out << row << '\n';
                return out.str();
            }());
            std::cout << "assembled " << result.bytes.size() << " bytes, "
                      << (ROM_SIZE - result.bytes.size()) << " ROM bytes free\n";
            return 0;
        }
        if (cmd == "dis") {
            std::cout << disassemble_bytes(read_hex(argv[2]));
            return 0;
        }
        if (cmd == "run") {
            const size_t max_steps = argc >= 4 ? static_cast<size_t>(std::stoull(argv[3])) : 100000;
            Cpu4004 cpu;
            cpu.reset();
            cpu.io.attach(0, [](uint8_t) { return Nibble{0}; }, [](uint8_t, Nibble v) { std::cout << std::hex << unsigned(v) << std::flush; });
            cpu.load_rom(read_hex(argv[2]));
            cpu.run(max_steps);
            std::cout << "\n";
            cpu.dump_timing(std::cerr);
            return 0;
        }
        usage();
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "i4004ws: " << e.what() << "\n";
        return 1;
    }
}
