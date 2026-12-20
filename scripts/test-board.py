#!/usr/bin/env python3
"""Cross-platform hardware smoke test for MCU FPGA Lab boards.

Requirements:
  - Python 3.8+
  - For ESP32-S3: esptool and pyserial (`pip install esptool pyserial`)
  - For Pico / Pico W: mounted Lab USB drive path (stdlib only)

Examples:
  python3 test-board.py --board esp32s3 --port /dev/ttyACM0
  python3 test-board.py --board esp32s3 --port COM3 --flash MCU-FPGA-Lab-ESP32-S3-octal-psram-app.bin
  python3 test-board.py --board pico --drive /run/media/user/5421-0080
"""
import argparse
import os
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

EXPECTED_STAGES = [
    "Stage 6 self-test passed",
    "Stage 7 self-test passed",
    "Stage 8 self-test passed",
    "Stage 9 self-test passed",
    "Stage 11 self-test passed",
    "Stage 12 self-test passed",
    "Stage 13 self-test passed",
    "Stage 14 self-test passed",
    "Stage 15 self-test passed",
]


def run_esptool(args):
    cmd = [sys.executable, "-m", "esptool", *args]
    return subprocess.run(cmd, capture_output=True, text=True)


def check_esp(chip: str, port: str, flash_bin: str | None, timeout_s: float) -> bool:
    ok = True
    label = "ESP32-S3" if chip == "esp32s3" else "ESP32"
    print(f"[{label}] Probing {port} with esptool...")
    res = run_esptool(["--chip", chip, "-p", port, "flash-id"])
    if res.returncode != 0:
        print("FAIL: esptool flash-id failed:")
        print(res.stdout + res.stderr)
        return False
    for line in res.stdout.splitlines():
        if any(k in line for k in ("Chip type:", "Features:", "Detected flash size:", "MAC:")):
            print("  " + line.strip())

    # Check partition table at 0x8000
    with tempfile.NamedTemporaryFile(suffix=".bin", delete=False) as tf:
        part_path = tf.name
    try:
        pr = run_esptool(["--chip", chip, "-p", port, "read-flash", "0x8000", "0x1000", part_path])
        if pr.returncode != 0:
            print("FAIL: could not read partition table at 0x8000")
            return False
        data = Path(part_path).read_bytes()
        parts = {}
        for i in range(0, 1024, 32):
            if data[i : i + 2] != b"\xaa\x50":
                break
            ptype, sub, off, sz, name = struct.unpack("<BBII16s", data[i + 2 : i + 28])
            pname = name.split(b"\x00", 1)[0].decode(errors="replace")
            parts[pname] = (off, sz)
        print("  Partitions:", ", ".join(f"{k}@{v[0]:#x}({v[1]//1024}K)" for k, v in parts.items()))
        if parts.get("factory") != (0x10000, 0x200000) or parts.get("storage") != (0x210000, 0x100000):
            print("WARN: partition layout differs from standard 4MB MCU FPGA Lab layout")
    finally:
        if os.path.exists(part_path):
            os.unlink(part_path)

    # Optional app-only flash
    if flash_bin:
        print(f"[ESP32-S3] Flashing app image {flash_bin} at 0x10000...")
        fr = run_esptool(["--chip", chip, "-p", port, "-b", "460800", "write-flash", "0x10000", flash_bin])
        if fr.returncode != 0:
            print("FAIL: esptool write-flash failed:")
            print(fr.stdout + fr.stderr)
            return False
        print("  PASS: app flashed and verified")

    # Capture boot logs over UART
    try:
        import serial  # type: ignore
    except ImportError:
        print("FAIL: pyserial is required for UART boot verification (`pip install pyserial`)")
        return False

    print(f"[ESP32-S3] Resetting and reading UART boot log ({timeout_s:.1f}s)...")
    s = serial.Serial(port, 115200, timeout=0.2)
    s.dtr = False
    s.rts = True
    time.sleep(0.1)
    s.rts = False
    end = time.time() + timeout_s
    buf = bytearray()
    while time.time() < end:
        chunk = s.read(512)
        if chunk:
            buf.extend(chunk)
    s.close()
    log = buf.decode("utf-8", errors="replace")

    for marker in EXPECTED_STAGES:
        if marker in log:
            print(f"  PASS: {marker}")
        else:
            print(f"  FAIL: missing '{marker}'")
            ok = False

    if "Waveform saved to wave.vcd" in log:
        print("  PASS: Waveform saved to wave.vcd")
    else:
        print("  WARN: 'Waveform saved to wave.vcd' not seen in boot window")

    ready_marker = "USB storage ready" if chip == "esp32s3" else "UART console ready"
    if ready_marker in log:
        print(f"  PASS: {ready_marker}")
    else:
        print(f"  FAIL: '{ready_marker}' not seen")
        ok = False

    if "Found 8MB PSRAM" in log or "SPI SRAM memory test OK" in log:
        print("  PASS: Octal PSRAM detected and tested")

    return ok


def check_drive(drive: str, label: str) -> bool:
    root = Path(drive)
    if not root.is_dir():
        print(f"FAIL: {label} Lab drive not found at {root}")
        return False
    ok = True
    for fname in ("PROJECT.V", "STATUS.TXT", "WAVE.VCD"):
        matches = [p for p in root.iterdir() if p.name.upper() == fname]
        if matches:
            print(f"  PASS: found {matches[0].name} ({matches[0].stat().st_size} bytes)")
        else:
            print(f"  FAIL: missing {fname}")
            ok = False
    status_files = [p for p in root.iterdir() if p.name.upper() == "STATUS.TXT"]
    if status_files:
        txt = status_files[0].read_text(errors="replace")
        print("--- STATUS.TXT ---")
        print(txt.strip())
        print("------------------")
        if "Boot self-test: PASS" in txt:
            print("  PASS: Boot self-test: PASS")
        else:
            print("  FAIL: Boot self-test did not pass")
            ok = False
    vcd_files = [p for p in root.iterdir() if p.name.upper() == "WAVE.VCD"]
    if vcd_files:
        vcd = vcd_files[0].read_text(errors="replace")
        if "$timescale" in vcd and "$enddefinitions" in vcd:
            print("  PASS: WAVE.VCD header valid")
        else:
            print("  FAIL: WAVE.VCD header invalid")
            ok = False
    return ok


def check_pico(drive: str) -> bool:
    return check_drive(drive, "Pico")


def main() -> int:
    ap = argparse.ArgumentParser(description="MCU FPGA Lab cross-platform board test suite")
    ap.add_argument("--board", choices=["esp32s3", "esp32", "pico"], required=True, help="Target board family")
    ap.add_argument("--port", help="Serial port for ESP32 / ESP32-S3 (e.g. /dev/ttyACM0 or COM3)")
    ap.add_argument("--flash", help="Optional ESP32 / ESP32-S3 app .bin to flash at 0x10000 before testing")
    ap.add_argument("--timeout", type=float, default=5.0, help="UART boot log capture seconds (default: 5.0)")
    ap.add_argument("--drive", help="Mounted Pico / Pico W (or ESP32-S3) Lab USB drive path")
    args = ap.parse_args()

    if args.board in ("esp32s3", "esp32"):
        if not args.port:
            ap.error(f"--port is required for --board {args.board}")
        passed = check_esp(args.board, args.port, args.flash, args.timeout)
        if passed and args.drive:
            passed = check_drive(args.drive, args.board.upper())
    else:
        if not args.drive:
            ap.error("--drive is required for --board pico")
        passed = check_pico(args.drive)

    print("\nRESULT:", "ALL CHECKS PASSED" if passed else "SOME CHECKS FAILED")
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
