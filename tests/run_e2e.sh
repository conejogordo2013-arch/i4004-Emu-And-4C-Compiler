#!/usr/bin/env bash
set -euo pipefail
make all

./4cc examples/test.c4 examples/test
basic_output="$(./emulator examples/test.hex --run | tr -d '\n')"
if [[ "${basic_output}" != "3213" ]]; then
    echo "expected basic output 3213, got ${basic_output}" >&2
    exit 1
fi
printf '%s\n' "${basic_output}"

./4cc examples/full.c4 examples/full
full_output="$(./emulator examples/full.hex --run | tr -d '\n')"
if [[ "${full_output}" != "921219" ]]; then
    echo "expected full output 921219, got ${full_output}" >&2
    exit 1
fi
printf '%s\n' "${full_output}"

./4cc examples/complete.c4 examples/complete
complete_output="$(./emulator examples/complete.hex --run | tr -d '\n')"
if [[ "${complete_output}" != "354" ]]; then
    echo "expected complete output 354, got ${complete_output}" >&2
    exit 1
fi
printf '%s\n' "${complete_output}"

./i4004asm examples/full.asm examples/full_from_asm --bin --dis
asm_roundtrip_output="$(./emulator examples/full_from_asm.hex --run | tr -d '\n')"
if [[ "${asm_roundtrip_output}" != "921219" ]]; then
    echo "expected assembled full output 921219, got ${asm_roundtrip_output}" >&2
    exit 1
fi
printf '%s\n' "${asm_roundtrip_output}"

./i4004asm examples/manual.asm examples/manual --bin --dis --map
manual_output="$(./emulator examples/manual.hex --run | tr -d '\n')"
if [[ "${manual_output}" != "4" ]]; then
    echo "expected manual assembly output 4, got ${manual_output}" >&2
    exit 1
fi
printf '%s\n' "${manual_output}"

if ./i4004asm <(printf 'HLT\n') /tmp/i4004_bad_halt >/tmp/i4004_bad_halt.out 2>&1; then
    echo "expected HLT to be rejected because the real i4004 has no halt opcode" >&2
    exit 1
fi

if ./i4004asm <(printf 'FIM R1, $12\n') /tmp/i4004_bad_pair >/tmp/i4004_bad_pair.out 2>&1; then
    echo "expected odd register pair FIM R1 to be rejected" >&2
    exit 1
fi

if ./i4004asm <(printf 'JMP $000\n') /tmp/i4004_bad_jmp_alias >/tmp/i4004_bad_jmp_alias.out 2>&1; then
    echo "expected JMP alias to be rejected because the real i4004 mnemonic is JUN" >&2
    exit 1
fi

if ./i4004asm <(printf 'OUT\n') /tmp/i4004_bad_out_alias >/tmp/i4004_bad_out_alias.out 2>&1; then
    echo "expected OUT alias to be rejected because the real i4004 mnemonic is WRR" >&2
    exit 1
fi


cat >/tmp/i4004_status_ram.asm <<'ASM'
FIM R0, $00
SRC R0
LDM 5
WRM
LDM 7
WR0
RDM
WRR
RD0
WRR
stop: JUN stop
ASM
./i4004asm /tmp/i4004_status_ram.asm /tmp/i4004_status_ram >/tmp/i4004_status_ram_asm.out
status_ram_output="$(./emulator /tmp/i4004_status_ram.hex --run --max-steps 10 | tr -d '\n')"
if [[ "${status_ram_output}" != "57" ]]; then
    echo "expected 4002 data/status RAM to stay separate and output 57, got ${status_ram_output}" >&2
    exit 1
fi


cat >/tmp/i4004_dcl_bank.asm <<'ASM'
FIM R0, $00
SRC R0
LDM 1
WRM
LDM 4
DCL
FIM R0, $00
SRC R0
LDM 2
WRM
LDM 3
DCL
FIM R0, $00
SRC R0
LDM 3
WRM
LDM 0
DCL
FIM R0, $00
SRC R0
RDM
WRR
LDM 4
DCL
FIM R0, $00
SRC R0
RDM
WRR
LDM 3
DCL
FIM R0, $00
SRC R0
RDM
WRR
stop: JUN stop
ASM
./i4004asm /tmp/i4004_dcl_bank.asm /tmp/i4004_dcl_bank >/tmp/i4004_dcl_bank_asm.out
dcl_bank_output="$(./emulator /tmp/i4004_dcl_bank.hex --run --max-steps 34 | tr -d '\n')"
if [[ "${dcl_bank_output}" != "123" ]]; then
    echo "expected DCL truth table to map accumulator codes 4 and 3 to separate banks and output 123, got ${dcl_bank_output}" >&2
    exit 1
fi

if rg -q '\bfe\b' examples/test.hex examples/full.hex examples/complete.hex; then
    echo "generated 4CC ROMs must not contain the old pseudo-HLT opcode fe" >&2
    exit 1
fi

rom_stats="$(./emulator examples/manual.hex --run --max-steps 4 --stats 2>&1 >/tmp/i4004_manual_stats.out)"
if [[ "$(tr -d '\n' </tmp/i4004_manual_stats.out)" != "4" ]]; then
    echo "expected stats run to preserve program stdout nibble 4" >&2
    exit 1
fi
if [[ "${rom_stats}" != *"instructions=4 clocks=40 max_clock_hz=740000"* ]]; then
    echo "expected timing stats to account for 4004 instruction clocks, got ${rom_stats}" >&2
    exit 1
fi

if ./i4004asm <(printf 'ORG $fff\nJUN $000\n') /tmp/i4004_rom_overflow >/tmp/i4004_rom_overflow.out 2>&1; then
    echo "expected ROM overflow past 4096 bytes to be rejected" >&2
    exit 1
fi

printf 'nibble data[240];\n' >/tmp/i4004_ram_overflow.c4
if ./4cc /tmp/i4004_ram_overflow.c4 /tmp/i4004_ram_overflow >/tmp/i4004_ram_overflow.out 2>&1; then
    echo "expected 4CC RAM overflow past the reserved 4004 window to be rejected" >&2
    exit 1
fi

if [[ ! -f examples/test.map ]] || ! rg -q '^RAM_USER_NIBBLES ' examples/test.map; then
    echo "expected 4CC to write a RAM/ROM map for workstation planning" >&2
    exit 1
fi

if [[ ! -f examples/manual.map ]] || ! rg -q '^ROM_FREE ' examples/manual.map; then
    echo "expected i4004asm --map to write ROM budget information" >&2
    exit 1
fi

./i4004ws asm examples/manual.asm /tmp/i4004_ws_manual >/tmp/i4004_ws_asm.out
if ! rg -q 'assembled 7 bytes' /tmp/i4004_ws_asm.out; then
    echo "expected workstation asm helper to report assembled size" >&2
    exit 1
fi
ws_output="$(./i4004ws run /tmp/i4004_ws_manual.hex 4 2>/tmp/i4004_ws_run.err | tr -d '\n')"
if [[ "${ws_output}" != "4" ]]; then
    echo "expected workstation run helper output 4, got ${ws_output}" >&2
    exit 1
fi
if ! rg -q 'instructions=4 clocks=40' /tmp/i4004_ws_run.err; then
    echo "expected workstation run helper to report timing stats" >&2
    exit 1
fi
