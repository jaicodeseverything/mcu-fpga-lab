#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
: "${PICO_SDK_PATH:?Set PICO_SDK_PATH to an initialized pico-sdk checkout}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp "$PICO_SDK_PATH"/lib/tinyusb/lib/fatfs/source/{ff.c,ff.h,diskio.h} "$tmp/"
cp pico/ffconf.h "$tmp/"
cc -std=c11 -Wall -Wextra -fsanitize=address,undefined -g -I"$tmp" -Ipico \
  "$tmp/ff.c" pico/diskio.c tests/test_pico_fs.c -o "$tmp/test"
"$tmp/test"
