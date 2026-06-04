#pragma once
#include "io.hpp"
#include <array>
#include <cstdint>
#include <iosfwd>
#include <set>
#include <string>
#include <vector>

namespace i4004 {

constexpr size_t ROM_SIZE = 4096;
constexpr size_t RAM_BANKS = 8;
constexpr size_t RAM_CHIPS_PER_BANK = 4;
constexpr size_t RAM_DATA_NIBBLES_PER_CHIP = 64;
constexpr size_t RAM_STATUS_NIBBLES_PER_CHIP = 16;
constexpr size_t RAM_DATA_NIBBLES = RAM_BANKS * RAM_CHIPS_PER_BANK * RAM_DATA_NIBBLES_PER_CHIP;
constexpr size_t RAM_STATUS_NIBBLES = RAM_BANKS * RAM_CHIPS_PER_BANK * RAM_STATUS_NIBBLES_PER_CHIP;
constexpr size_t RAM_NIBBLES = RAM_DATA_NIBBLES;
constexpr uint32_t MAX_CLOCK_HZ = 740000;
constexpr uint8_t CLOCKS_PER_INSTRUCTION_CYCLE = 8;

struct TraceEntry {
    uint16_t pc;
    uint8_t opcode;
    std::string mnemonic;
};

struct Cpu4004 {
    std::array<Nibble, 16> r{};       // sixteen 4-bit scratch registers
    Nibble acc = 0;                   // 4-bit accumulator
    bool carry = false;
    bool test = false;
    uint16_t pc = 0;                  // 12-bit program counter
    std::array<uint16_t, 3> stack{};  // three-level hardware return stack
    uint8_t sp = 0;
    std::array<uint8_t, ROM_SIZE> rom{};
    std::array<Nibble, RAM_DATA_NIBBLES> ram{};
    std::array<Nibble, RAM_STATUS_NIBBLES> ram_status{};
    uint8_t ram_addr = 0;          // 8-bit address latched by SRC for the selected 4002 bank.
    uint8_t current_ram_bank = 0;  // logical 4002 RAM bank selected by DCL truth table; reset selects bank 0.
    uint8_t current_rom_port = 0;  // 4001 ROM I/O port selected by SRC.
    bool halted = false;
    uint8_t last_opcode = 0;
    uint64_t clock_count = 0;
    uint64_t instruction_count = 0;
    IoRegistry io;
    std::vector<TraceEntry> trace;
    std::set<uint16_t> breakpoints;

    void reset();
    void load_rom(const std::vector<uint8_t>& bytes, uint16_t base = 0);
    uint8_t fetch();
    void step(bool debug = false);
    void run(size_t max_steps = 100000, bool debug = false);
    void dump_state(std::ostream& os) const;
    void dump_memory(std::ostream& os, bool dump_rom, uint16_t start, uint16_t count) const;
    void dump_timing(std::ostream& os) const;
    void add_breakpoint(uint16_t address);
};

std::string decode_mnemonic(uint8_t opcode, uint8_t next = 0);
uint8_t instruction_clocks(uint8_t opcode);

} // namespace i4004
