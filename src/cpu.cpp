#include "cpu.hpp"
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace i4004 {

static Nibble nib(uint8_t v) { return static_cast<Nibble>(v & 0x0f); }
static uint16_t addr12(uint16_t v) { return static_cast<uint16_t>(v & 0x0fff); }
static uint8_t dcl_bank(uint8_t acc) {
    static constexpr uint8_t bank_for_code[] = {0, 1, 2, 4, 3, 5, 6, 7};
    return bank_for_code[acc & 0x07];
}

bool is_two_word_instruction(uint8_t op) {
    const uint8_t hi = op >> 4;
    return hi == 0x1 || hi == 0x4 || hi == 0x5 || hi == 0x7 || (hi == 0x2 && (op & 1) == 0);
}

IoRegistry::IoRegistry() {
    for (auto& p : ports_) {
        p.read = [](uint8_t) { return Nibble{0}; };
        p.write = [](uint8_t, Nibble) {};
    }
}
void IoRegistry::attach(uint8_t port, PortRead read, PortWrite write) {
    ports_[port & 0x0f] = {read ? read : [](uint8_t) { return Nibble{0}; },
                           write ? write : [](uint8_t, Nibble) {}};
}
Nibble IoRegistry::in(uint8_t port) { return nib(ports_[port & 0x0f].read(port & 0x0f)); }
void IoRegistry::out(uint8_t port, Nibble value) { ports_[port & 0x0f].write(port & 0x0f, nib(value)); }

uint8_t instruction_clocks(uint8_t op) {
    return static_cast<uint8_t>((is_two_word_instruction(op) ? 2 : 1) * CLOCKS_PER_INSTRUCTION_CYCLE);
}

std::string decode_mnemonic(uint8_t op, uint8_t next) {
    std::ostringstream s;
    const uint8_t hi = op >> 4, lo = op & 0x0f;
    switch (hi) {
    case 0x0: s << (op == 0 ? "NOP" : "ILL"); break;
    case 0x1: s << "JCN " << unsigned(lo) << ",$" << std::hex << unsigned(next); break;
    case 0x2: s << ((lo & 1) ? "SRC R" : "FIM R") << unsigned(lo & 0x0e); break;
    case 0x3: s << ((lo & 1) ? "JIN R" : "FIN R") << unsigned(lo & 0x0e); break;
    case 0x4: s << "JUN"; break;
    case 0x5: s << "JMS"; break;
    case 0x6: s << "INC R" << unsigned(lo); break;
    case 0x7: s << "ISZ R" << unsigned(lo); break;
    case 0x8: s << "ADD R" << unsigned(lo); break;
    case 0x9: s << "SUB R" << unsigned(lo); break;
    case 0xa: s << "LD R" << unsigned(lo); break;
    case 0xb: s << "XCH R" << unsigned(lo); break;
    case 0xc: s << "BBL " << unsigned(lo); break;
    case 0xd: s << "LDM " << unsigned(lo); break;
    case 0xe: {
        static const char* names[] = {"WRM","WMP","WRR","WPM","WR0","WR1","WR2","WR3","SBM","RDM","RDR","ADM","RD0","RD1","RD2","RD3"};
        s << names[lo]; break;
    }
    case 0xf: {
        static const char* names[] = {"CLB","CLC","IAC","CMC","CMA","RAL","RAR","TCC","DAC","TCS","STC","DAA","KBP","DCL","ILL","ILL"};
        s << names[lo]; break;
    }}
    return s.str();
}

void Cpu4004::reset() {
    r.fill(0); acc = 0; carry = false; test = false; pc = 0; stack.fill(0); sp = 0;
    ram.fill(0); ram_status.fill(0); ram_addr = 0; current_ram_bank = 0; current_rom_port = 0; halted = false; last_opcode = 0;
    clock_count = 0; instruction_count = 0; trace.clear();
}
void Cpu4004::load_rom(const std::vector<uint8_t>& bytes, uint16_t base) {
    if (base >= rom.size() || bytes.size() > rom.size() - base) {
        throw std::runtime_error("ROM image exceeds the Intel 4004 12-bit address space");
    }
    for (size_t i = 0; i < bytes.size(); ++i) rom[base + i] = bytes[i];
}
uint8_t Cpu4004::fetch() { const uint8_t b = rom[pc & 0x0fff]; pc = addr12(pc + 1); return b; }

void Cpu4004::step(bool debug) {
    if (halted) return;
    const uint16_t op_pc = pc;
    const uint8_t op = fetch();
    last_opcode = op;
    const uint8_t hi = op >> 4, lo = op & 0x0f;
    clock_count += instruction_clocks(op);
    ++instruction_count;
    trace.push_back({op_pc, op, decode_mnemonic(op, rom[pc & 0x0fff])});
    if (trace.size() > 4096) trace.erase(trace.begin());

    auto push = [&](uint16_t ret) { stack[sp % 3] = addr12(ret); sp = (sp + 1) % 3; };
    auto pop = [&]() { sp = (sp + 2) % 3; return stack[sp % 3]; };
    auto rpaddr = [&](uint8_t pair) { return static_cast<uint8_t>(((r[pair] & 0xf) << 4) | (r[pair + 1] & 0xf)); };
    auto ram_data_index = [&]() { return static_cast<uint16_t>((current_ram_bank & 0x07) * 256u + ram_addr); };
    auto ram_status_index = [&](uint8_t status) {
        const uint8_t chip_and_register = static_cast<uint8_t>(ram_addr >> 4);
        return static_cast<uint16_t>((current_ram_bank & 0x07) * 64u + chip_and_register * 4u + (status & 0x03));
    };
    auto ram_port = [&]() { return static_cast<uint8_t>(((current_ram_bank & 0x07) << 2) | ((ram_addr >> 6) & 0x03)); };

    switch (hi) {
    case 0x0: if (op != 0x00) halted = true; break; // 0x01..0x0f are illegal on a real Intel 4004.
    case 0x1: { // JCN condition, next byte low address; keeps current high page
        const uint8_t target = fetch();
        bool c = false;
        if (lo & 0x1) c |= !test;
        if (lo & 0x2) c |= carry;
        if (lo & 0x4) c |= (acc == 0);
        if (lo & 0x8) c = !c;
        if (c) pc = (pc & 0x0f00) | target;
        break;
    }
    case 0x2:
        if (lo & 1) { ram_addr = rpaddr(lo & 0x0e); current_rom_port = static_cast<uint8_t>((ram_addr >> 4) & 0x0f); }
        else { const uint8_t v = fetch(); r[lo] = nib(v >> 4); r[lo + 1] = nib(v); }
        break;
    case 0x3:
        if (lo & 1) pc = (pc & 0x0f00) | rpaddr(lo & 0x0e);
        else { const uint8_t v = rom[(pc & 0x0f00) | rpaddr(lo & 0x0e)]; r[lo] = nib(v >> 4); r[lo + 1] = nib(v); }
        break;
    case 0x4: { const uint8_t n = fetch(); pc = addr12((lo << 8) | n); break; }
    case 0x5: { const uint8_t n = fetch(); push(pc); pc = addr12((lo << 8) | n); break; }
    case 0x6: r[lo] = nib(r[lo] + 1); break;
    case 0x7: { const uint8_t target = fetch(); r[lo] = nib(r[lo] + 1); if (r[lo] != 0) pc = (pc & 0x0f00) | target; break; }
    case 0x8: { const uint8_t sum = acc + r[lo] + (carry ? 1 : 0); acc = nib(sum); carry = sum > 0x0f; break; }
    case 0x9: { const int diff = int(acc) - int(r[lo]) - (carry ? 1 : 0); acc = nib(diff); carry = diff < 0; break; }
    case 0xa: acc = nib(r[lo]); break;
    case 0xb: { const Nibble t = acc; acc = nib(r[lo]); r[lo] = t; break; }
    case 0xc: acc = nib(lo); pc = pop(); break;
    case 0xd: acc = nib(lo); break;
    case 0xe:
        switch (lo) {
        case 0x0: ram[ram_data_index()] = acc; break;                // WRM
        case 0x1: io.out(ram_port(), acc); break;                    // WMP
        case 0x2: io.out(current_rom_port, acc); break;              // WRR
        case 0x3: rom[ram_data_index() % ROM_SIZE] = acc; break;     // WPM (4008/4009 program RAM model)
        case 0x4: case 0x5: case 0x6: case 0x7: ram_status[ram_status_index(lo - 4)] = acc; break;
        case 0x8: { const int diff = int(acc) - int(ram[ram_data_index()]) - (carry ? 1 : 0); acc = nib(diff); carry = diff < 0; break; }
        case 0x9: acc = ram[ram_data_index()]; break;                // RDM
        case 0xa: acc = io.in(current_rom_port); break;              // RDR
        case 0xb: { const uint8_t sum = acc + ram[ram_data_index()] + (carry ? 1 : 0); acc = nib(sum); carry = sum > 0xf; break; }
        case 0xc: case 0xd: case 0xe: case 0xf: acc = ram_status[ram_status_index(lo - 12)]; break;
        }
        break;
    case 0xf:
        switch (lo) {
        case 0x0: acc = 0; carry = false; break;
        case 0x1: carry = false; break;
        case 0x2: { const uint8_t sum = acc + 1; acc = nib(sum); carry = sum > 0xf; break; }
        case 0x3: carry = !carry; break;
        case 0x4: acc = nib(~acc); break;
        case 0x5: { const bool nc = (acc & 0x8) != 0; acc = nib((acc << 1) | (carry ? 1 : 0)); carry = nc; break; }
        case 0x6: { const bool nc = (acc & 0x1) != 0; acc = nib((acc >> 1) | (carry ? 0x8 : 0)); carry = nc; break; }
        case 0x7: acc = carry ? 1 : 0; carry = false; break;
        case 0x8: acc = nib(acc - 1); carry = acc == 0x0f; break;
        case 0x9: acc = carry ? 10 : 9; carry = false; break;
        case 0xa: carry = true; break;
        case 0xb: {
            const bool had_carry = carry;
            if (acc > 9 || had_carry) {
                const uint8_t sum = acc + 6;
                acc = nib(sum);
                carry = had_carry || sum > 0x0f;
            }
            break;
        }
        case 0xc:
            switch (acc & 0x0f) {
            case 0x0: case 0x1: case 0x2: acc = nib(acc); break;
            case 0x4: acc = 0x3; break;
            case 0x8: acc = 0x4; break;
            default: acc = 0xf; break;
            }
            break;
        case 0xd: current_ram_bank = dcl_bank(acc); break;
        default: halted = true; break; // 0xfe and 0xff are illegal on a real Intel 4004.
        }
        break;
    }
    if (debug) dump_state(std::cout);
}

void Cpu4004::run(size_t max_steps, bool debug) {
    for (size_t i = 0; i < max_steps && !halted; ++i) {
        if (breakpoints.count(pc)) break;
        step(debug);
    }
}
void Cpu4004::dump_state(std::ostream& os) const {
    os << "PC=$" << std::hex << std::setw(3) << std::setfill('0') << pc
       << " OP=$" << std::setw(2) << unsigned(last_opcode)
       << " A=$" << unsigned(acc) << " C=" << carry
       << " SP=" << std::dec << unsigned(sp)
       << " INS=" << instruction_count << " CLK=" << clock_count << " R:";
    for (size_t i = 0; i < r.size(); ++i) os << ' ' << std::hex << unsigned(r[i]);
    os << "\n";
}
void Cpu4004::dump_memory(std::ostream& os, bool dump_rom, uint16_t start, uint16_t count) const {
    for (uint16_t i = 0; i < count; ++i) {
        if (i % 16 == 0) os << "\n$" << std::hex << std::setw(3) << std::setfill('0') << (start + i) << ':';
        os << ' ' << std::setw(dump_rom ? 2 : 1) << unsigned(dump_rom ? rom[(start + i) % ROM_SIZE] : ram[(start + i) % RAM_NIBBLES]);
    }
    os << "\n";
}
void Cpu4004::dump_timing(std::ostream& os) const {
    const double seconds = static_cast<double>(clock_count) / static_cast<double>(MAX_CLOCK_HZ);
    os << "instructions=" << instruction_count
       << " clocks=" << clock_count
       << " max_clock_hz=" << MAX_CLOCK_HZ
       << " elapsed_us=" << std::fixed << std::setprecision(3) << (seconds * 1000000.0)
       << "\n";
}
void Cpu4004::add_breakpoint(uint16_t address) { breakpoints.insert(addr12(address)); }

} // namespace i4004
