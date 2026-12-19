#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."
binary=$(mktemp)
trap 'rm -f "$binary"' EXIT
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g main/vsim.c tests/test_vsim.c -o "$binary"
"$binary"
