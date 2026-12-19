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
for path in sorted(source.glob("*.bin")):
    data = path.read_bytes()
    (target / path.name).write_bytes(data)
    manifest[path.name] = {"size": len(data), "sha256": hashlib.sha256(data).hexdigest()}
if len(manifest) != 4:
    raise SystemExit("Expected four firmware images")
(target / "SHA256SUMS.txt").write_text((source / "SHA256SUMS.txt").read_text())
(root / "website" / "manifest.js").write_text("const firmwareManifest = " + json.dumps(manifest, indent=2) + ";\n")
