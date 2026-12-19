#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source "${IDF_PATH:-$HOME/.espressif/v6.1.1/esp-idf}/export.sh" >/dev/null
for variant in no-psram octal-psram; do
  build="build-s3-$variant"
  mkdir -p "$build"
  idf.py -B "$build" -D "SDKCONFIG=$PWD/$build/sdkconfig" \
    -D "SDKCONFIG_DEFAULTS=$PWD/sdkconfig.defaults;$PWD/config/s3-$variant.defaults" build
  mkdir -p release-firmware
  cp "$build/MCU_FPGA_Lab.bin" "release-firmware/MCU-FPGA-Lab-ESP32-S3-$variant-app.bin"
  (cd "$build" && python -m esptool --chip esp32s3 merge-bin --output "../release-firmware/MCU-FPGA-Lab-ESP32-S3-$variant-full.bin" @flash_args)
done
(cd release-firmware && sha256sum *.bin > SHA256SUMS.txt)
python3 scripts/sync-website-firmware.py
