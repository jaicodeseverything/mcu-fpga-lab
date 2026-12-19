#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."
binary=$(mktemp)
trap 'rm -f "$binary" test-wave.tmp' EXIT
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g main/vsim.c tests/test_vsim.c -o "$binary"
"$binary"
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g main/vsim.c main/vcd.c tests/test_vcd.c -o "$binary"
"$binary"
