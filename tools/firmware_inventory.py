#!/usr/bin/env python3
"""Inventory and compare extracted Artosyn firmware partitions."""
from __future__ import annotations
import hashlib
import json
import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(Path(__file__).resolve().parent))
from otra_extract import OtraImage  # noqa: E402

FIRMWARE_DIR = Path(os.environ.get("FIRMWARE_DIR", ROOT / "extracted" / "Firmware_固件"))
IMAGES = [
    ("v1", "Avatar_Gnd_39.44.18.img", ROOT / "work/gnd_extracted"),
    ("x", "AvatarX_Gnd_39.44.18.img", ROOT / "work/x_extracted"),
    ("lite", "AvatarLite_Gnd_39.44.18.img", ROOT / "work/AvatarLite_Gnd_extracted"),
    ("mini", "AvatarMini_Gnd_39.44.18.img", ROOT / "work/AvatarMini_Gnd_extracted"),
    ("se", "AvatarSE_Gnd_39.44.18.img", ROOT / "work/AvatarSE_Gnd_extracted"),
    ("sky", "Avatar_Sky_39.44.18.img", ROOT / "work/Avatar_Sky_extracted"),
]

def digest(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()

def main() -> None:
    result = {"images": {}, "identical_partition_groups": []}
    by_name: dict[str, list[dict]] = {}
    for label, filename, extracted in IMAGES:
        path = FIRMWARE_DIR / filename
        if not path.exists():
            print(f"skip {label}: {path} not found", file=sys.stderr)
            continue
        data = path.read_bytes()
        img = OtraImage(data)
        entry = {
            "file": str(path.relative_to(ROOT)),
            "file_size": len(data),
            "file_sha256": digest(path),
            "sdk_version": img.sdk_version,
            "header_version": img.header_version,
            "compressed": img.compressed,
            "object_version": img.object_version,
            "depend_version": img.depend_version,
            "partitions": [],
            "segments": [],
        }
        for p in img.part_info0 + img.part_info1:
            part = dict(p)
            payload = extracted / f"{p['name']}.img"
            if payload.exists():
                part.update(payload_size=payload.stat().st_size, payload_sha256=digest(payload))
                by_name.setdefault(p["name"], []).append({"image": label, **part})
            else:
                part["payload_present"] = False
            entry["partitions"].append(part)
        for index, seg in enumerate(img.segment_info0 + img.segment_info1):
            entry["segments"].append({"index": index, **seg})
        result["images"][label] = entry
    for name, copies in sorted(by_name.items()):
        groups: dict[str, list[str]] = {}
        for copy in copies:
            groups.setdefault(copy.get("payload_sha256", "missing"), []).append(copy["image"])
        if len(groups) == 1 and len(copies) > 1:
            result["identical_partition_groups"].append({"partition": name, "images": next(iter(groups.values())), "sha256": next(iter(groups))})
    out = ROOT / "analysis"
    out.mkdir(exist_ok=True)
    (out / "firmware-inventory.json").write_text(json.dumps(result, indent=2) + "\n")
    lines = ["# Firmware partition inventory", "", "Generated from the original OTRA images; hashes are SHA-256 of decompressed partition payloads.", ""]
    for label, entry in result["images"].items():
        lines += [f"## {label}: `{entry['file']}`", "", f"- Container SHA-256: `{entry['file_sha256']}`", f"- SDK: `{entry['sdk_version']}`; header v{entry['header_version']}; compressed={entry['compressed']}", "", "| Partition | Flash offset | Declared length | Upgrade | Payload bytes | Payload SHA-256 |", "|---|---:|---:|---:|---:|---|"]
        for p in entry["partitions"]:
            lines.append(f"| {p['name']} | 0x{p['flash_offset']:x} | 0x{p['length']:x} | {p['upgrade']} | {p.get('payload_size', 'missing')} | `{p.get('payload_sha256', 'missing')}` |")
        lines.append("")
    lines += ["## Byte-identical payloads across all images that contain them", ""]
    for group in result["identical_partition_groups"]:
        lines.append(f"- `{group['partition']}`: {', '.join(group['images'])} — `{group['sha256']}`")
    (out / "firmware-inventory.md").write_text("\n".join(lines) + "\n")
    print(f"Wrote {out / 'firmware-inventory.json'} and firmware-inventory.md")
    for label, entry in result["images"].items():
        print(label, len(entry["partitions"]), "partitions", len(entry["segments"]), "segments")

if __name__ == "__main__":
    main()
