#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace i4004 {

struct AssemblyResult {
    std::vector<uint8_t> bytes;
    std::map<std::string, uint16_t> labels;
    std::vector<std::string> listing;
};

AssemblyResult assemble_source(const std::string& source);
std::vector<uint8_t> assemble_bytes(const std::string& source);
std::string bytes_to_hex(const std::vector<uint8_t>& bytes);
std::string disassemble_bytes(const std::vector<uint8_t>& bytes, uint16_t base = 0);

} // namespace i4004
