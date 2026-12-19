#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
: "${PICO_SDK_PATH:?Set PICO_SDK_PATH to a pico-sdk checkout with tinyusb, lwip and cyw43-driver submodules}"
cmake -S pico -B build-pico-unified -G Ninja -DPICO_SDK_PATH="$PICO_SDK_PATH" -DPICO_BOARD=pico_w
cmake --build build-pico-unified
mkdir -p release-firmware
cp build-pico-unified/MCU-FPGA-Lab-Pico-Pico-W.uf2 release-firmware/
(cd release-firmware && sha256sum MCU-FPGA-Lab-Pico-Pico-W.uf2 > PICO-SHA256SUMS.txt)
if [ -f release-firmware/SHA256SUMS.txt ]; then
  python3 scripts/sync-website-firmware.py
fi
