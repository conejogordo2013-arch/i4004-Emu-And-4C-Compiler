#include "cpu.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

using namespace i4004;

static std::vector<uint8_t> read_hex(const std::string& path) {
    std::ifstream in(path);
    std::vector<uint8_t> out;
    std::string tok;
    while (in >> tok) out.push_back(static_cast<uint8_t>(std::stoul(tok, nullptr, 16) & 0xff));
    return out;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: emulator <program.hex> [--run] [--stats] [--max-steps N]\n";
        return 2;
    }

    bool run_immediately = false;
    bool print_stats = false;
    size_t max_steps = 100000;
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--run") run_immediately = true;
        else if (arg == "--stats") print_stats = true;
        else if (arg == "--max-steps") {
            if (++i >= argc) {
                std::cerr << "emulator: --max-steps expects a value\n";
                return 2;
            }
            try {
                max_steps = static_cast<size_t>(std::stoull(argv[i]));
            } catch (const std::exception&) {
                std::cerr << "emulator: invalid --max-steps value: " << argv[i] << "\n";
                return 2;
            }
        } else {
            std::cerr << "emulator: unknown option: " << arg << "\n";
            return 2;
        }
    }

    Cpu4004 cpu;
    try {
        cpu.reset();
        cpu.io.attach(0, [](uint8_t) { return Nibble{0}; }, [](uint8_t, Nibble v) { std::cout << std::hex << unsigned(v) << std::flush; });
        cpu.load_rom(read_hex(argv[1]));
    } catch (const std::exception& e) {
        std::cerr << "emulator: " << e.what() << "\n";
        return 1;
    }

    if (run_immediately) {
        cpu.run(max_steps);
        std::cout << "\n";
        if (print_stats) cpu.dump_timing(std::cerr);
        return 0;
    }

    std::string line, cmd;
    std::cout << "4004 debugger: step | run | timing | reset | state | break <hex> | rom <start> <count> | ram <start> <count> | trace | quit\n";
    while (std::cout << "> " && std::getline(std::cin, line)) {
        std::istringstream is(line); is >> cmd;
        if (cmd == "step") cpu.step(true);
        else if (cmd == "run") cpu.run(max_steps, false);
        else if (cmd == "timing") cpu.dump_timing(std::cout);
        else if (cmd == "reset") { cpu.reset(); cpu.load_rom(read_hex(argv[1])); }
        else if (cmd == "state") cpu.dump_state(std::cout);
        else if (cmd == "break") { unsigned a; is >> std::hex >> a; cpu.add_breakpoint(a); }
        else if (cmd == "rom" || cmd == "ram") { unsigned s=0,c=64; is >> std::hex >> s >> c; cpu.dump_memory(std::cout, cmd=="rom", s, c); }
        else if (cmd == "trace") for (auto& t : cpu.trace) std::cout << std::hex << t.pc << ": " << t.mnemonic << "\n";
        else if (cmd == "quit" || cmd == "exit") break;
    }
}
