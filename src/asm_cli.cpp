#include "assembler.hpp"
#include "cpu.hpp"
#include <cctype>
#include <fstream>
#include <iostream>
#include <sstream>
#include <iomanip>
#include <stdexcept>
#include <string>

using namespace i4004;

namespace {

std::string read_file(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot open " + path);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

void write_text(const std::string& path, const std::string& text) {
    std::ofstream out(path);
    if (!out) throw std::runtime_error("cannot write " + path);
    out << text;
}

void write_binary(const std::string& path, const std::vector<uint8_t>& bytes) {
    std::ofstream out(path, std::ios::binary);
    if (!out) throw std::runtime_error("cannot write " + path);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

std::string join_listing(const AssemblyResult& result) {
    std::ostringstream out;
    for (const auto& row : result.listing) out << row << '\n';
    return out.str();
}

std::string join_map(const AssemblyResult& result) {
    std::ostringstream out;
    out << "ROM_BYTES " << result.bytes.size() << '\n';
    out << "ROM_FREE " << (ROM_SIZE - result.bytes.size()) << '\n';
    out << "LABELS\n";
    for (const auto& [name, address] : result.labels) {
        if (!name.empty() && std::isupper(static_cast<unsigned char>(name[0]))) continue;
        out << std::hex << std::setw(3) << std::setfill('0') << address << " " << name << '\n';
    }
    return out.str();
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "usage: i4004asm <input.asm> <out-prefix> [--bin] [--lst] [--dis] [--map]\n";
        return 2;
    }

    try {
        const AssemblyResult result = assemble_source(read_file(argv[1]));
        const std::string prefix = argv[2];
        write_text(prefix + ".hex", bytes_to_hex(result.bytes));

        bool write_bin_flag = false;
        bool write_lst_flag = true;
        bool write_dis_flag = false;
        bool write_map_flag = false;
        for (int i = 3; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--bin") write_bin_flag = true;
            else if (arg == "--lst") write_lst_flag = true;
            else if (arg == "--no-lst") write_lst_flag = false;
            else if (arg == "--dis") write_dis_flag = true;
            else if (arg == "--map") write_map_flag = true;
            else throw std::runtime_error("unknown option: " + arg);
        }

        if (write_bin_flag) write_binary(prefix + ".bin", result.bytes);
        if (write_lst_flag) write_text(prefix + ".lst", join_listing(result));
        if (write_dis_flag) write_text(prefix + ".dis", disassemble_bytes(result.bytes));
        if (write_map_flag) write_text(prefix + ".map", join_map(result));
    } catch (const std::exception& e) {
        std::cerr << "i4004asm: " << e.what() << "\n";
        return 1;
    }
}
