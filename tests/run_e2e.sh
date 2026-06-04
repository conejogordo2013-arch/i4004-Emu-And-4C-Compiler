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

./i4004asm examples/manual.asm examples/manual --bin --dis
manual_output="$(./emulator examples/manual.hex --run | tr -d '\n')"
if [[ "${manual_output}" != "4" ]]; then
    echo "expected manual assembly output 4, got ${manual_output}" >&2
    exit 1
fi
printf '%s\n' "${manual_output}"
