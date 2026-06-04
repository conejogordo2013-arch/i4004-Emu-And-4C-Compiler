# Intel 4004 Emulator and 4CC Toolchain Architecture

## 1. Goals and Phases

The ecosystem is split into explicit phases so each layer can be validated independently:

1. **Architecture design:** CPU, memory, I/O, debugger, compiler, assembler, and test pipeline contracts.
2. **Core CPU:** minimal fetch/decode/execute engine with basic data movement, arithmetic, and jumping.
3. **Full ISA:** Intel 4004 instruction families, 4-bit arithmetic, register pairs, stack, memory, and port I/O.
4. **Debugger:** stepping, breakpoints, state viewing, memory dumps, and trace logging.
5. **4CC language design:** C-like language constrained to nibble-oriented Intel 4004 targets.
6. **Compiler frontend:** preprocessor, lexer, parser, and an IR-shaped AST.
7. **Code generation:** 4CC IR to Intel 4004 assembly and binary ROM bytes.
8. **End-to-end validation:** compile a 4CC program and run it inside the emulator.

## 2. CPU Architecture

### 2.1 Registers

The emulator represents the Intel 4004 programmer-visible CPU state with:

| Component | Width | Count | Purpose |
| --- | ---: | ---: | --- |
| Accumulator `A` | 4 bits | 1 | Primary ALU operand/result register. |
| Scratch registers `R0..R15` | 4 bits | 16 | General 4-bit registers; even/odd pairs form 8-bit register pairs. |
| Carry flag `C` | 1 bit | 1 | Arithmetic carry/borrow and rotate input/output. |
| Test flag `T` | 1 bit | 1 | External condition input for conditional branches. |
| Program counter `PC` | 12 bits | 1 | Addresses 4 KiB of ROM; loaders and assemblers reject larger images. |
| Hardware stack | 12 bits/entry | 3 | Three-level call/return stack for `JMS`/`BBL`. |

All public register writes are masked to 4 bits where appropriate. The program counter is masked to 12 bits after branches, calls, returns, and fetch increments.

### 2.2 Stack

The Intel 4004 has a hardware return stack rather than a RAM stack. The emulator models this as three 12-bit entries and a circular stack pointer. `JMS` pushes the return PC; `BBL` pops and places a 4-bit return value in the accumulator.

## 3. Memory Model

### 3.1 ROM

ROM is a byte-addressed 4096-byte program store because 4004 opcodes are 8-bit instruction bytes addressed by the 12-bit PC. Multi-byte instructions fetch immediate bytes from consecutive ROM addresses. The assembler and emulator fail rather than wrap or truncate images that exceed this hard 4096-byte ceiling.

### 3.2 RAM

RAM is nibble-based and follows the 4002 organization: each logical DCL-selected bank contains four 4002 RAM chips, each chip has 64 data nibbles and 16 status nibbles, and the emulator exposes all eight logical DCL bank combinations (2048 data nibbles plus 512 status nibbles). `DCL` decodes the low three accumulator bits with the Intel command-line truth table (`000->0`, `001->1`, `010->2`, `100->3`, `011->4`, `101->5`, `110->6`, `111->7`), reset selects bank 0, and `SRC` latches the 8-bit chip/register/character address inside that bank. `RDM`, `WRM`, `ADM`, and `SBM` operate on the selected data character; `RD0..RD3` and `WR0..WR3` operate on the four status characters for the selected 4002 register. The 4CC backend intentionally uses bank 0 and the directly `SRC`-selectable 8-bit window for portable generated code. User 4CC storage is capped at 239 nibbles, with `$ef` reserved for function returns and `$f0..$ff` reserved for expression temporaries.

### 3.3 Addressing Conventions

- Register pairs use `R0:R1`, `R2:R3`, ..., `R14:R15`; assembler operands for pair instructions must name the even register.
- A pair forms an 8-bit value: high nibble in the even register and low nibble in the odd register.
- The emulator maps that pair into the selected 4002 bank without aliasing data characters and status characters.

## 4. Instruction Cycle

Each CPU step performs:

1. **Fetch:** read `ROM[PC]`, store as current opcode, increment `PC` modulo 4096.
2. **Decode:** split opcode into high and low nibbles and identify the instruction family.
3. **Execute:** perform register, memory, ALU, branch, stack, or I/O side effects.
4. **Trace/debug:** append a trace entry and optionally print CPU state.

The emulator is intentionally deterministic: one call to `step()` executes exactly one instruction unless an illegal opcode has already stopped execution. One-word instructions add 8 clocks and two-word instructions add 16 clocks to the timing counters; elapsed time is reported against the 740 kHz maximum clock. The real Intel 4004 has no `HLT` instruction; programs that need to stop should branch to a self-loop such as `JUN stop`.

## 5. Instruction Set Scope

The implementation covers the Intel 4004 instruction families:

- Control: `NOP`, `JCN`, `JUN`, `JMS`, `BBL`, `ISZ`.
- Register/immediate: `FIM`, `SRC`, `FIN`, `JIN`, `INC`, `LDM`, `LD`, `XCH`.
- ALU: `ADD`, `SUB`, `IAC`, `DAC`, `CLB`, `CLC`, `STC`, `CMC`, `CMA`, `RAL`, `RAR`, `TCC`, `TCS`, `DAA`, `KBP`.
- RAM/I/O group: `WRM`, `WMP`, `WRR`, `WPM`, `WR0..WR3`, `SBM`, `RDM`, `RDR`, `ADM`, `RD0..RD3`, `DCL`.

For host integration, ROM-port I/O uses the real Intel 4004 `WRR` and `RDR` mnemonics. Non-4004 mnemonics and aliases such as `HLT`/`HALT`, `JMP`, `CALL`, `RET`, `OUT`, `IN`, and `MOV` are rejected so emitted ROM bytes remain suitable for real hardware-oriented tooling.

## 6. I/O System

The I/O layer is a 16-entry registry. Each port can provide:

- `read(port) -> nibble`
- `write(port, nibble)`

This is sufficient for:

- stdout-style hexadecimal output,
- scripted input simulation,
- future graphics/framebuffer devices,
- test doubles in automated tests.

Unregistered ports are safe no-ops returning zero.

## 7. Emulator Structure

Core modules:

- `include/cpu.hpp`: CPU state, memory arrays, public stepping/running/debug APIs.
- `include/io.hpp`: port callback types and registry interface.
- `include/assembler.hpp`: shared assembler/disassembler API.
- `src/cpu.cpp`: instruction decoding and execution.
- `src/assembler.cpp`: label-aware Intel 4004 assembler, hex writer, listing generator, and disassembler.
- `src/asm_cli.cpp`: standalone `.asm` to `.hex`/`.bin`/`.lst`/`.dis`/`.map` tool.
- `src/workstation_cli.cpp`: compact assemble/disassemble/run helper for workstation-style edit/build/run loops.
- `src/emulator_cli.cpp`: ROM loading, stdout port binding, and debugger shell.
- `src/4cc.cpp`: 4CC compiler frontend and 4004 code generator using the shared assembler core.

Important data structures:

```cpp
struct Cpu4004 {
    std::array<Nibble, 16> r;
    Nibble acc;
    bool carry;
    bool test;
    uint16_t pc;
    std::array<uint16_t, 3> stack;
    uint8_t sp;
    std::array<uint8_t, ROM_SIZE> rom;
    std::array<Nibble, RAM_DATA_NIBBLES> ram;
    std::array<Nibble, RAM_STATUS_NIBBLES> ram_status;
    uint8_t ram_addr;
    uint8_t current_ram_bank; // logical bank after DCL truth-table decode
    uint8_t current_rom_port;
    uint64_t clock_count;
    uint64_t instruction_count;
    IoRegistry io;
    std::vector<TraceEntry> trace;
    std::set<uint16_t> breakpoints;
};
```

```cpp
class IoRegistry {
    std::array<IoPort, 16> ports;
    void attach(uint8_t port, PortRead read, PortWrite write);
    Nibble in(uint8_t port);
    void out(uint8_t port, Nibble value);
};
```

## 8. Debugger Design

The debugger shell and the `i4004ws` helper are intentionally small and scriptable:

| Command | Behavior |
| --- | --- |
| `step` | Execute one instruction and print state. |
| `run` | Continue until an illegal opcode stop, breakpoint, or step limit. |
| `timing` | Print retired instructions, clocks, 740 kHz ceiling, and simulated elapsed microseconds. |
| `reset` | Reset CPU and reload ROM. |
| `state` | Print PC, opcode, accumulator, carry, stack pointer, registers. |
| `break <hex>` | Add a PC breakpoint. |
| `rom <start> <count>` | Dump ROM bytes. |
| `ram <start> <count>` | Dump RAM nibbles. |
| `trace` | Print recent instruction trace. |

## 9. 4CC Language Design

4CC is a minimal C-like language for nibble machines.

### 9.1 Syntax

```c
#define LIMIT 4
nibble x;
x = LIMIT;
while (x) {
    out(x);
    x = x - 1;
}
```

### 9.2 Types

| Type | Meaning |
| --- | --- |
| `bit` | Boolean 0/1 value normalized on store. |
| `nibble` | 4-bit integer. Arithmetic wraps modulo 16. |
| `byte` | Two-nibble value with constant assignments split across low/high nibbles. |
| `addr` | Three-nibble 12-bit logical address/pointer value. |

The implemented compiler supports static variables for all basic types, fixed-size arrays, and flattened structs.

### 9.3 Structs

Structs are flattened memory layouts only. A struct value is a base address plus compile-time offsets; there is no hidden runtime metadata, allocator, constructor, or padding magic unless explicitly requested by the ABI.

### 9.4 Constants and Operators

Constants are compile-time names handled by the preprocessor and constant evaluator. Core operators are `+`, `-`, `==`, `!=`, `<`, `>`, `<=`, `>=`, `&&`, `||`, and `!`; conditions are normalized as non-zero boolean tests.

### 9.5 Control Flow

Supported design-level control flow:

- `if (expr) { ... }`
- `while (expr) { ... }`
- `goto label;`
- labels
- simple function calls with static parameter slots and expression returns

### 9.6 Functions

Functions are planned as static call targets lowered to `JMS` and `BBL`. Because the hardware stack is only three levels deep, the compiler must either reject deep call graphs or use a future software stack convention for larger programs.

### 9.7 Pointers

Pointers are explicit `addr` values. Static array indexes lower to fixed linear RAM offsets; pointer dereference remains an explicit low-level/ASM-escape expansion point. There is no memory safety runtime.

## 10. 4CC Compilation Pipeline

```text
.c4 source
  -> preprocessor (#include, #define, #ifdef/#else/#endif)
  -> lexer tokens
  -> parser AST
  -> memory-oriented IR
  -> 4004 assembly
  -> assembler
  -> hex/binary ROM image
  -> emulator
```

The current `4cc` executable emits both `.asm` and `.hex` files. The IR is represented as a syntax tree plus a symbol table mapping variables and flattened struct fields to nibble RAM offsets. Code generation is deliberately unoptimized and favors readable Intel 4004 assembly over compact output. The standalone `i4004asm` tool consumes the same assembly syntax and shares the same assembler core, so compiler output and hand-written `.asm` files are validated identically.

## 11. Initial Code Generation Strategy

- Each `bit`/`nibble` variable is assigned one linear RAM nibble; `bit` stores are normalized to 0/1.
- `byte` and `addr` reserve two and three nibbles respectively; constant assignments populate each stored nibble while scalar expression reads operate on the low nibble.
- Static arrays and struct values are flattened at compile time into fixed linear RAM offsets such as `arr[3]` and `object.field`.
- `FIM R0, addr` + `SRC R0` selects a RAM location.
- `RDM` loads a variable into `A`.
- `WRM` stores `A` into a variable.
- Recursive expression temporaries use reserved high RAM cells beginning at `$f0`.
- `out(expr)` and `out(port, expr)` evaluate into `A`, select a ROM I/O port, and emit `WRR`.
- `if`, `else`, `while`, labels, `goto`, comparisons, and simple calls use generated labels plus `JCN`, `JUN`, `JMS`, and `BBL` assembly.

## 12. End-to-End Test Contract

The example program must demonstrate:

- variables,
- assignments,
- arithmetic,
- a loop,
- an `if` statement,
- I/O output,
- generated assembly,
- generated ROM hex,
- emulator execution.



## 13. Implemented 4CC Feature Matrix

| Feature | Status | Lowering |
| --- | --- | --- |
| `bit` | Implemented | Boolean 0/1 value stored in one linear RAM nibble with store-time normalization. |
| `nibble` | Implemented | One RAM nibble. |
| `byte` | Implemented storage | Two RAM nibbles; constants are split across nibbles and scalar reads use the low nibble. |
| `addr` | Implemented storage | Three RAM nibbles; constants are split across nibbles for pointer/address conventions. |
| arrays | Implemented | Static fixed-size arrays flattened to linear RAM offsets. |
| `struct` | Implemented | Compile-time flattened field symbols and fixed offsets. |
| `const` | Implemented | Compile-time expression evaluation. |
| `+`, `-` | Implemented | Accumulator arithmetic through temporary RAM and `ADD`/`SUB`. |
| `==`, `!=`, `<`, `>`, `<=`, `>=` | Implemented | Subtraction plus `JCN`-based branch synthesis. |
| `&&`, `||`, `!` | Implemented | Boolean normalization and generated conditional branches. |
| `if`/`else`, `while` | Implemented | Generated labels and conditional jumps. |
| labels / `goto` | Implemented | Direct real `JUN` instruction. |
| `fn`/`function`, parameters, `call`, `return expr` | Implemented | Static parameter slots, `JMS`, a hidden return nibble, and `BBL` over the Intel 4004 3-level hardware stack. |
| `in(port)`, `out(expr)`, `out(port, expr)` | Implemented | Host I/O callback through ROM I/O port reads/writes. |
| `asm { ... }` | Implemented | Raw Intel 4004 assembly is inserted into generated ASM before shared assembly. |
| standard `.h4` headers | Implemented | Minimal `stdio`, `stdlib`, `math`, and `gfx` helpers in `lib4cc/`. |

Multi-nibble arithmetic and pointer dereference are represented by reserved storage conventions and are natural next expansion points for stricter production-oriented code generation.


## 14. Standalone Intel 4004 Assembler

The assembler is a strict Intel 4004 tool rather than a compiler-only helper. It supports:

- labels and 12-bit target resolution,
- `ORG` for absolute placement in a flat ROM image,
- `DB`/`.DB`/`BYTE` and `HEX` data emission,
- Intel 4004 mnemonics for control, register-pair, ALU, RAM, and I/O instructions,
- `.hex`, optional `.bin`, `.lst`, and `.dis` outputs.

The end-to-end tests compile 4CC to `.asm`, assemble that `.asm` again with `i4004asm`, run the result in the emulator, and also run a hand-written assembly program.
