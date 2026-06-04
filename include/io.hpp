#pragma once
#include <array>
#include <cstdint>
#include <functional>

namespace i4004 {

using Nibble = uint8_t;
using PortRead = std::function<Nibble(uint8_t)>;
using PortWrite = std::function<void(uint8_t, Nibble)>;

struct IoPort {
    PortRead read;
    PortWrite write;
};

class IoRegistry {
public:
    IoRegistry();
    void attach(uint8_t port, PortRead read, PortWrite write);
    Nibble in(uint8_t port);
    void out(uint8_t port, Nibble value);
private:
    std::array<IoPort, 16> ports_;
};

} // namespace i4004
