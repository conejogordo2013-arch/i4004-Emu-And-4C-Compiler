#include "assembler.hpp"
#include "cpu.hpp"
#include <algorithm>
#include <cctype>
#include <iomanip>
#include <sstream>
#include <vector>
#include <stdexcept>
#include <utility>

namespace i4004 {
namespace {

struct ParsedLine {
    int line = 0;
    uint16_t pc = 0;
    std::string label;
    std::string op;
    std::vector<std::string> args;
    std::string original;
};

std::string trim(const std::string& s) {
    const size_t begin = s.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) return {};
    const size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(begin, end - begin + 1);
}

std::string upper(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

std::string strip_comment(std::string line) {
    bool quoted = false;
    for (size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '"') quoted = !quoted;
        if (!quoted && (line[i] == ';' || (line[i] == '/' && i + 1 < line.size() && line[i + 1] == '/'))) return line.substr(0, i);
    }
    return line;
}

std::vector<std::string> split_operands(std::string text) {
    for (char& c : text) if (c == ',' || c == '\t') c = ' ';
    std::istringstream in(text);
    std::vector<std::string> out;
    for (std::string tok; in >> tok;) out.push_back(tok);
    return out;
}

bool is_ident_start(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_' || c == '.'; }
bool is_ident(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.'; }

int parse_register(const std::string& token) {
    const std::string t = upper(token);
    int r = 0;
    if (t.size() >= 2 && t[0] == 'R') r = std::stoi(t.substr(1), nullptr, 0);
    else r = std::stoi(t, nullptr, 0);
    if (r < 0 || r > 15) throw std::runtime_error("register out of range: " + token);
    return r;
}

int parse_pair(const std::string& token) {
    const int r = parse_register(token);
    if (r & 1) throw std::runtime_error("register pair must start on an even register: " + token);
    return r & 0x0e;
}

int parse_number_token(const std::string& token, const std::map<std::string, uint16_t>& labels) {
    if (token.empty()) throw std::runtime_error("empty expression");
    const std::string u = upper(token);
    if (labels.count(token)) return labels.at(token);
    if (labels.count(u)) return labels.at(u);
    if (token.size() > 1 && token[0] == '$') return std::stoi("0x" + token.substr(1), nullptr, 0);
    if (token.size() > 2 && token[0] == '0' && (token[1] == 'b' || token[1] == 'B')) {
        int v = 0;
        for (size_t i = 2; i < token.size(); ++i) {
            if (token[i] != '0' && token[i] != '1') throw std::runtime_error("bad binary literal: " + token);
            v = (v << 1) | (token[i] - '0');
        }
        return v;
    }
    if (token.size() > 1 && token.back() == 'H') return std::stoi(token.substr(0, token.size() - 1), nullptr, 16);
    if (token.size() > 1 && token.back() == 'B') return std::stoi(token.substr(0, token.size() - 1), nullptr, 2);
    return std::stoi(token, nullptr, 0);
}

int value(const std::string& token, const std::map<std::string, uint16_t>& labels) {
    std::string t = trim(token);
    int sign = 1;
    if (!t.empty() && (t[0] == '+' || t[0] == '-')) {
        sign = t[0] == '-' ? -1 : 1;
        t = t.substr(1);
    }
    return sign * parse_number_token(t, labels);
}

uint8_t u8(int v, const std::string& what) {
    if (v < 0 || v > 0xff) throw std::runtime_error(what + " out of 8-bit range");
    return static_cast<uint8_t>(v & 0xff);
}

uint8_t nib(int v, const std::string& what) {
    if (v < 0 || v > 0x0f) throw std::runtime_error(what + " out of 4-bit range");
    return static_cast<uint8_t>(v & 0x0f);
}

uint16_t addr12(int v, const std::string& what) {
    if (v < 0 || v > 0x0fff) throw std::runtime_error(what + " out of 12-bit range");
    return static_cast<uint16_t>(v & 0x0fff);
}

int jcn_condition(const std::string& op) {
    const std::string u = upper(op);
    if (u == "JZ" || u == "JZERO") return 0x4;
    if (u == "JNZ" || u == "JNOTZERO") return 0xc;
    if (u == "JC" || u == "JCARRY") return 0x2;
    if (u == "JNC" || u == "JNOTCARRY") return 0xa;
    if (u == "JT" || u == "JTEST") return 0x1;
    if (u == "JNT" || u == "JNOTTEST") return 0x9;
    return -1;
}

size_t instr_size(const std::string& op, const std::vector<std::string>& args, const std::map<std::string, uint16_t>& labels, uint16_t pc) {
    const std::string u = upper(op);
    if (u.empty()) return 0;
    if (u == "ORG") return 0;
    if (u == "DB" || u == ".DB" || u == "BYTE" || u == ".BYTE") return args.size();
    if (u == "HEX") {
        size_t count = 0;
        for (const std::string& a : args) count += (a.size() + 1) / 2;
        return count;
    }
    if (u == "JCN" || u == "FIM" || u == "JUN" || u == "JMP" || u == "JMS" || u == "ISZ" || jcn_condition(u) >= 0) return 2;
    if (u == "MOV") return 2;
    if (u == "CALL") return 2;
    if (u == "RET") return 1;
    (void)labels;
    (void)pc;
    return 1;
}

std::vector<uint8_t> emit_instruction(const ParsedLine& line, const std::map<std::string, uint16_t>& labels) {
    const std::string op = upper(line.op);
    const auto& a = line.args;
    auto need = [&](size_t n) {
        if (a.size() != n) throw std::runtime_error("line " + std::to_string(line.line) + ": " + op + " expects " + std::to_string(n) + " operand(s)");
    };
    auto val = [&](size_t idx) { return value(a.at(idx), labels); };
    auto jtarget = [&](size_t idx) { return u8(val(idx) & 0xff, "JCN target"); };

    std::vector<uint8_t> b;
    const int cond = jcn_condition(op);
    if (op == "ORG") return b;
    if (op == "DB" || op == ".DB" || op == "BYTE" || op == ".BYTE") {
        for (size_t i = 0; i < a.size(); ++i) b.push_back(u8(val(i), "DB value"));
        return b;
    }
    if (op == "HEX") {
        for (std::string h : a) {
            if (h.size() % 2) h = "0" + h;
            for (size_t i = 0; i < h.size(); i += 2) b.push_back(u8(std::stoi(h.substr(i, 2), nullptr, 16), "HEX byte"));
        }
        return b;
    }
    if (op == "NOP") { need(0); b.push_back(0x00); }
    else if (op == "JCN") { need(2); b.push_back(0x10 | nib(val(0), "JCN condition")); b.push_back(jtarget(1)); }
    else if (cond >= 0) { need(1); b.push_back(0x10 | cond); b.push_back(jtarget(0)); }
    else if (op == "FIM") { need(2); b.push_back(0x20 | parse_pair(a[0])); b.push_back(u8(val(1), "FIM immediate")); }
    else if (op == "SRC") { need(1); b.push_back(0x21 | parse_pair(a[0])); }
    else if (op == "FIN") { need(1); b.push_back(0x30 | parse_pair(a[0])); }
    else if (op == "JIN") { need(1); b.push_back(0x31 | parse_pair(a[0])); }
    else if (op == "JUN" || op == "JMP") { need(1); uint16_t x = addr12(val(0), op + " target"); b.push_back(0x40 | ((x >> 8) & 0x0f)); b.push_back(x & 0xff); }
    else if (op == "JMS" || op == "CALL") { need(1); uint16_t x = addr12(val(0), "JMS target"); b.push_back(0x50 | ((x >> 8) & 0x0f)); b.push_back(x & 0xff); }
    else if (op == "INC") { need(1); b.push_back(0x60 | parse_register(a[0])); }
    else if (op == "ISZ") { need(2); b.push_back(0x70 | parse_register(a[0])); b.push_back(jtarget(1)); }
    else if (op == "ADD") { need(1); b.push_back(0x80 | parse_register(a[0])); }
    else if (op == "SUB") { need(1); b.push_back(0x90 | parse_register(a[0])); }
    else if (op == "LD") { need(1); b.push_back(0xa0 | parse_register(a[0])); }
    else if (op == "XCH") { need(1); b.push_back(0xb0 | parse_register(a[0])); }
    else if (op == "MOV") { need(2); b.push_back(0xa0 | parse_register(a[1])); b.push_back(0xb0 | parse_register(a[0])); }
    else if (op == "BBL") { need(1); b.push_back(0xc0 | nib(val(0), "BBL value")); }
    else if (op == "RET") { need(0); b.push_back(0xc0); }
    else if (op == "LDM") { need(1); b.push_back(0xd0 | nib(val(0), "LDM value")); }
    else {
        static const std::map<std::string, uint8_t> single = {
            {"WRM",0xe0},{"WMP",0xe1},{"WRR",0xe2},{"OUT",0xe2},{"WPM",0xe3},
            {"WR0",0xe4},{"WR1",0xe5},{"WR2",0xe6},{"WR3",0xe7},{"SBM",0xe8},
            {"RDM",0xe9},{"RDR",0xea},{"IN",0xea},{"ADM",0xeb},{"RD0",0xec},{"RD1",0xed},{"RD2",0xee},{"RD3",0xef},
            {"CLB",0xf0},{"CLC",0xf1},{"IAC",0xf2},{"CMC",0xf3},{"CMA",0xf4},{"RAL",0xf5},{"RAR",0xf6},{"TCC",0xf7},
            {"DAC",0xf8},{"TCS",0xf9},{"STC",0xfa},{"DAA",0xfb},{"KBP",0xfc},{"DCL",0xfd}
        };
        const auto it = single.find(op);
        if (it == single.end()) throw std::runtime_error("line " + std::to_string(line.line) + ": unknown opcode " + op);
        need(0);
        b.push_back(it->second);
    }
    return b;
}

} // namespace

AssemblyResult assemble_source(const std::string& source) {
    std::vector<ParsedLine> lines;
    std::map<std::string, uint16_t> labels;
    uint16_t pc = 0;
    std::istringstream input(source);
    std::string raw;
    int line_no = 0;

    while (std::getline(input, raw)) {
        ++line_no;
        std::string line = trim(strip_comment(raw));
        if (line.empty()) continue;

        ParsedLine parsed;
        parsed.line = line_no;
        parsed.original = raw;

        size_t colon = line.find(':');
        if (colon != std::string::npos) {
            std::string maybe = trim(line.substr(0, colon));
            if (!maybe.empty() && is_ident_start(maybe[0])) {
                bool valid = true;
                for (char c : maybe) valid = valid && is_ident(c);
                if (valid) {
                    labels[maybe] = pc;
                    labels[upper(maybe)] = pc;
                    parsed.label = maybe;
                    line = trim(line.substr(colon + 1));
                }
            }
        }
        if (line.empty()) continue;

        std::istringstream ls(line);
        ls >> parsed.op;
        std::string rest;
        std::getline(ls, rest);
        parsed.args = split_operands(rest);
        parsed.pc = pc;

        if (upper(parsed.op) == "ORG") {
            if (parsed.args.size() != 1) throw std::runtime_error("line " + std::to_string(line_no) + ": ORG expects one address");
            pc = addr12(value(parsed.args[0], labels), "ORG address");
            parsed.pc = pc;
        } else {
            pc = addr12(pc + static_cast<uint16_t>(instr_size(parsed.op, parsed.args, labels, pc)), "program counter");
        }
        lines.push_back(parsed);
    }

    AssemblyResult result;
    result.labels = labels;
    pc = 0;
    for (const ParsedLine& line : lines) {
        const std::string op = upper(line.op);
        if (op == "ORG") {
            const uint16_t new_pc = addr12(value(line.args[0], labels), "ORG address");
            if (new_pc < result.bytes.size()) throw std::runtime_error("line " + std::to_string(line.line) + ": ORG cannot move backwards in flat output");
            result.bytes.resize(new_pc, 0x00);
            pc = new_pc;
            continue;
        }
        std::vector<uint8_t> emitted = emit_instruction(line, labels);
        std::ostringstream listing;
        listing << std::hex << std::setw(3) << std::setfill('0') << pc << "  ";
        for (uint8_t x : emitted) listing << std::setw(2) << unsigned(x) << ' ';
        listing << "  " << trim(strip_comment(line.original));
        result.listing.push_back(listing.str());
        if (result.bytes.size() + emitted.size() > ROM_SIZE) {
            throw std::runtime_error("line " + std::to_string(line.line) + ": program exceeds the Intel 4004 4096-byte ROM address space");
        }
        result.bytes.insert(result.bytes.end(), emitted.begin(), emitted.end());
        pc = addr12(pc + static_cast<uint16_t>(emitted.size()), "program counter");
    }
    return result;
}

std::vector<uint8_t> assemble_bytes(const std::string& source) {
    return assemble_source(source).bytes;
}

std::string bytes_to_hex(const std::vector<uint8_t>& bytes) {
    std::ostringstream out;
    for (uint8_t byte : bytes) out << std::hex << std::nouppercase << unsigned(byte) << ' ';
    out << '\n';
    return out.str();
}

std::string disassemble_bytes(const std::vector<uint8_t>& bytes, uint16_t base) {
    std::ostringstream out;
    uint16_t pc = base & 0x0fff;
    for (size_t i = 0; i < bytes.size();) {
        const uint8_t op = bytes[i];
        const bool two = ((op >> 4) == 0x1) || ((op >> 4) == 0x4) || ((op >> 4) == 0x5) || ((op >> 4) == 0x7) || (((op >> 4) == 0x2) && ((op & 1) == 0));
        const uint8_t next = (two && i + 1 < bytes.size()) ? bytes[i + 1] : 0;
        out << std::hex << std::setw(3) << std::setfill('0') << pc << "  " << std::setw(2) << unsigned(op);
        if (two) out << ' ' << std::setw(2) << unsigned(next); else out << "   ";
        out << "  " << decode_mnemonic(op, next) << '\n';
        i += two ? 2 : 1;
        pc = static_cast<uint16_t>((pc + (two ? 2 : 1)) & 0x0fff);
    }
    return out.str();
}

} // namespace i4004
