#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."
source "${IDF_PATH:-$HOME/.espressif/v6.1.1/esp-idf}/export.sh" >/dev/null
idf.py -B build-emulator build
cd build-emulator
python -m esptool --chip esp32s3 merge-bin --output qemu-flash.bin --pad-to-size 4MB @flash_args
q="$HOME/.espressif/tools/qemu-xtensa/esp_develop_9.2.2_20260417"
export LD_LIBRARY_PATH="$q/extra-lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
# QEMU does not emulate the USB drive. Stop after the boot test.
timeout 15 "$q/qemu/bin/qemu-system-xtensa" -machine esp32s3 \
  -drive file=qemu-flash.bin,if=mtd,format=raw -nographic -no-reboot || {
    status=$?
    if [ "$status" -ne 124 ]; then exit "$status"; fi
  }
