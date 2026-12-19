#!/usr/bin/env python3
"""Pack an RP2040 flash image into 256-byte UF2 blocks."""
import struct
import sys
from pathlib import Path
raw = Path(sys.argv[1]).read_bytes()
# The two persistent storage slots start at 0x1d0000.
if len(raw) > 0x1d0000:
    raise SystemExit("Firmware overlaps reserved storage")
count = (len(raw) + 255) // 256
with Path(sys.argv[2]).open("wb") as out:
    for i in range(count):
        payload = raw[i*256:(i+1)*256].ljust(256, b"\xff")
        header = struct.pack("<8I", 0x0A324655, 0x9E5D5157, 0x2000,
                             0x10000000+i*256, 256, i, count, 0xE48BFF56)
        out.write(header + payload + bytes(220) + struct.pack("<I", 0x0AB16F30))
print(f"UF2: {count} blocks")
