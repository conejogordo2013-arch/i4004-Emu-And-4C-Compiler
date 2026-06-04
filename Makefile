CXX ?= c++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -pedantic -Iinclude -O2

all: emulator 4cc i4004asm i4004ws

emulator: src/cpu.cpp src/emulator_cli.cpp include/cpu.hpp include/io.hpp
	$(CXX) $(CXXFLAGS) src/cpu.cpp src/emulator_cli.cpp -o $@

i4004asm: src/assembler.cpp src/asm_cli.cpp src/cpu.cpp include/assembler.hpp include/cpu.hpp include/io.hpp
	$(CXX) $(CXXFLAGS) src/assembler.cpp src/cpu.cpp src/asm_cli.cpp -o $@

4cc: src/4cc.cpp src/assembler.cpp src/cpu.cpp include/assembler.hpp include/cpu.hpp include/io.hpp
	$(CXX) $(CXXFLAGS) src/4cc.cpp src/assembler.cpp src/cpu.cpp -o $@

i4004ws: src/workstation_cli.cpp src/assembler.cpp src/cpu.cpp include/assembler.hpp include/cpu.hpp include/io.hpp
	$(CXX) $(CXXFLAGS) src/workstation_cli.cpp src/assembler.cpp src/cpu.cpp -o $@

clean:
	rm -f emulator 4cc i4004asm i4004ws examples/test.asm examples/full.asm examples/complete.asm examples/full_from_asm.asm examples/*.hex examples/*.lst examples/*.bin examples/*.dis examples/*.map

.PHONY: all clean
