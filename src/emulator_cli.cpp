#include "cpu.hpp"
#include <fstream>
#include <iostream>
#include <sstream>

using namespace i4004;

static std::vector<uint8_t> read_hex(const std::string& path) {
    std::ifstream in(path);
    std::vector<uint8_t> out;
    std::string tok;
    while (in >> tok) out.push_back(static_cast<uint8_t>(std::stoul(tok, nullptr, 16) & 0xff));
    return out;
}

int main(int argc, char** argv) {
    if (argc < 2) { std::cerr << "usage: emulator <program.hex> [--run]\n"; return 2; }
    Cpu4004 cpu;
    cpu.reset();
    cpu.io.attach(0, [](uint8_t) { return Nibble{0}; }, [](uint8_t, Nibble v) { std::cout << std::hex << unsigned(v) << std::flush; });
    cpu.load_rom(read_hex(argv[1]));
    if (argc > 2 && std::string(argv[2]) == "--run") { cpu.run(); std::cout << "\n"; return 0; }

    std::string line, cmd;
    std::cout << "4004 debugger: step | run | reset | state | break <hex> | rom <start> <count> | ram <start> <count> | trace | quit\n";
    while (std::cout << "> " && std::getline(std::cin, line)) {
        std::istringstream is(line); is >> cmd;
        if (cmd == "step") cpu.step(true);
        else if (cmd == "run") cpu.run(100000, false);
        else if (cmd == "reset") { cpu.reset(); cpu.load_rom(read_hex(argv[1])); }
        else if (cmd == "state") cpu.dump_state(std::cout);
        else if (cmd == "break") { unsigned a; is >> std::hex >> a; cpu.add_breakpoint(a); }
        else if (cmd == "rom" || cmd == "ram") { unsigned s=0,c=64; is >> std::hex >> s >> c; cpu.dump_memory(std::cout, cmd=="rom", s, c); }
        else if (cmd == "trace") for (auto& t : cpu.trace) std::cout << std::hex << t.pc << ": " << t.mnemonic << "\n";
        else if (cmd == "quit" || cmd == "exit") break;
    }
}
