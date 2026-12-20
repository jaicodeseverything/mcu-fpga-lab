#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source "${IDF_PATH:-$HOME/.espressif/v6.1.1/esp-idf}/export.sh" >/dev/null
build="build-esp32"
mkdir -p "$build"
rm -rf "$build"
idf.py -B "$build" -D IDF_TARGET=esp32 -D "SDKCONFIG=$PWD/$build/sdkconfig" \
  -D "SDKCONFIG_DEFAULTS=$PWD/config/esp32.defaults" build
mkdir -p release-firmware
cp "$build/MCU_FPGA_Lab.bin" "release-firmware/MCU-FPGA-Lab-ESP32-app.bin"
(cd "$build" && python -m esptool --chip esp32 merge-bin --output "../release-firmware/MCU-FPGA-Lab-ESP32-full.bin" @flash_args)
(cd release-firmware && sha256sum *.bin > SHA256SUMS.txt)
python3 scripts/sync-website-firmware.py
