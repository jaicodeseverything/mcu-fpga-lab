#!/usr/bin/env python3
"""Copy release firmware into the static site and refresh its manifest."""
import hashlib
import json
from pathlib import Path

root = Path(__file__).resolve().parent.parent
source = root / "release-firmware"
target = root / "website" / "firmware"
target.mkdir(parents=True, exist_ok=True)
manifest = {}
for path in sorted([*source.glob("*.bin"), *source.glob("*.uf2")]):
    data = path.read_bytes()
    (target / path.name).write_bytes(data)
    manifest[path.name] = {"size": len(data), "sha256": hashlib.sha256(data).hexdigest()}
if len(list(source.glob("*.bin"))) < 4:
    raise SystemExit("Expected at least four ESP32/ESP32-S3 images")
for path in source.glob("*SHA256SUMS.txt"):
    (target / path.name).write_text(path.read_text())
(root / "website" / "manifest.js").write_text("const firmwareManifest = " + json.dumps(manifest, indent=2) + ";\n")
