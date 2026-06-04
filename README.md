# Intel 4004 Emulator and 4CC Toolchain

This repository contains a complete educational Intel 4004 ecosystem: an emulator, debugger CLI, standalone Intel 4004 assembler, disassembler/listing support, and a C-like language named **4CC** that lowers to real Intel 4004 assembly and ROM hex.

## Build

```sh
make all
```

Build products:

- `emulator`: loads and runs space-separated hex ROM images.
- `i4004asm`: assembles `.asm` files to `.hex`, optional `.bin`, `.lst`, and `.dis` files.
- `4cc`: compiles `.c4` 4CC programs to `.asm` and `.hex` through the same assembler core used by `i4004asm`.

## Run the end-to-end examples

```sh
tests/run_e2e.sh
```

The script validates five complete flows:

1. `examples/test.c4`: basic variables, arithmetic, loop, `if`, and output.
2. `examples/full.c4`: preprocessor constants, flattened structs, `byte`/`addr` declarations, a simple function, call/return, comparisons, labels, `goto`, and output.
3. `examples/complete.c4`: `bit`, arrays, function parameters, logical operators, `in(port)`, `out(port, value)`, standard `.h4` includes, graphics-style I/O, and `asm { ... }` escape.
4. `examples/full.asm`: the assembly emitted by `4cc`, reassembled by standalone `i4004asm`, then executed in the emulator.
5. `examples/manual.asm`: hand-written Intel 4004 assembly assembled by `i4004asm` and run in the emulator.

Each 4CC flow is:

1. 4CC source code.
2. `4cc` preprocessing, lexing, parsing, AST/IR lowering, and Intel 4004 assembly generation.
3. Shared assembler-core emission to `.hex` ROM bytes.
4. `emulator` loads the ROM image and executes it.

## Standalone assembler

```sh
./i4004asm examples/manual.asm examples/manual --bin --dis
./emulator examples/manual.hex --run
```

Assembler features include labels, `ORG`, `DB`/`.DB`, `HEX`, aliases such as `JMP`/`CALL`/`RET`, conditional pseudo-ops `JZ`, `JNZ`, `JC`, `JNC`, `JT`, `JNT`, and Intel 4004 mnemonics for control flow, register pairs, ALU, RAM, and I/O instructions.

## Debugger

```sh
./emulator examples/test.hex
```

Commands include `step`, `run`, `reset`, `state`, `break <hex>`, `rom <start> <count>`, `ram <start> <count>`, `trace`, and `quit`.

## 4CC language implemented now

Implemented 4CC features include:

- `#include`, `#define`, `#ifdef`, `#else`, and `#endif` preprocessing.
- `bit`, `nibble`, `byte`, and `addr` declarations.
- Static arrays such as `nibble data[16]`.
- Flattened `struct` declarations and `object.field` access.
- `const` compile-time values.
- Arithmetic, comparisons, and logical operators: `+`, `-`, `==`, `!=`, `<`, `>`, `<=`, `>=`, `&&`, `||`, `!`.
- `if`/`else`, `while`, labels, `goto`, `call`, and `function name(type arg) { ... return expr; }` functions.
- `in(port)`, `out(expr)`, and `out(port, expr)` host I/O.
- `asm { ... }` escape blocks for raw Intel 4004 assembly.
- Minimal standard headers in `lib4cc/`: `stdio.h4`, `stdlib.h4`, `math.h4`, and `gfx.h4`.
