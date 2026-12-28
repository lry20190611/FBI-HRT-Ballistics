"""Create FHB overrides for FBI HRT ammunition with native-equivalent armor penetration.

Only ArmorPenetration start/end values inside [40, 60] are rewritten. All other
bytes in the two FBI HRT XML files are preserved. The mapping is the least-squares
fit of FHB's realistic armor outcome (penetration probability, damage reduction and
blunt damage, with the scanned 60 torso / 50 helmet reference maxima) to native
all-or-nothing penetration across FBI HRT's actual torso protection tiers
(30, 40, 45, 50, 52, 55, 60). It never lowers an AP value and caps the result at 70.
"""
from __future__ import annotations

import argparse
import re
import xml.etree.ElementTree as ET
from collections import Counter
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
GAME_ROOT = REPO_ROOT.parents[1]
DEFAULT_SOURCE = GAME_ROOT / "mods_upload" / "FBI HRT" / "equipment"
DEFAULT_OUTPUT = REPO_ROOT / "equipment"

FILES = ("firearm_ammo_hrt.xml", "firearm_ammo_enemy_hrt.xml")
AP_MAP = {40: 49, 42: 49, 45: 53, 50: 57, 52: 60, 54: 60, 55: 64, 60: 70}
AMMO_RE = re.compile(rb"<Ammo\b[^>]*>.*?</Ammo>", re.S)
AP_TAG_RE = re.compile(rb"<ArmorPenetration\b[^>]*>", re.S)
AP_ATTR_RE = re.compile(rb'\b(start|end)="([^"]+)"')


def mapped(value: str) -> str:
    number = float(value)
    key = int(round(number))
    if abs(number - key) < 1e-9 and key in AP_MAP:
        return str(AP_MAP[key])
    return value


def transform(data: bytes):
    counts = Counter()
    changed_ammo = set()
    ammo_count = 0

    def rewrite_ammo(match: re.Match[bytes]) -> bytes:
        nonlocal ammo_count
        ammo_count += 1
        block = match.group(0)
        name_match = re.search(rb'<Ammo\b[^>]*\bname="([^"]+)"', block)
        name = name_match.group(1).decode("utf-8") if name_match else "?"
        tag_match = AP_TAG_RE.search(block)
        if not tag_match:
            return block

        def rewrite_attr(attr_match: re.Match[bytes]) -> bytes:
            attr, raw = attr_match.group(1).decode("ascii"), attr_match.group(2).decode("ascii")
            new = mapped(raw)
            if new != raw:
                counts[(raw, new)] += 1
                changed_ammo.add(name)
            return f'{attr}="{new}"'.encode("ascii")

        tag = AP_ATTR_RE.sub(rewrite_attr, tag_match.group(0))
        return block[: tag_match.start()] + tag + block[tag_match.end() :]

    result = AMMO_RE.sub(rewrite_ammo, data)
    return result, ammo_count, changed_ammo, counts


def mask_ap(data: bytes) -> bytes:
    # Replace each ArmorPenetration tag with an empty tag so a byte comparison
    # of the masked files proves nothing outside those tags changed.
    return AP_TAG_RE.sub(b"<ArmorPenetration/>", data)


def verify(source: bytes, target: bytes):
    if mask_ap(source) != mask_ap(target):
        raise SystemExit("non-ArmorPenetration bytes changed")
    ET.fromstring(source)
    ET.fromstring(target)
    src_root = ET.fromstring(source)
    dst_root = ET.fromstring(target)
    for a, b in zip(src_root.findall("Ammo"), dst_root.findall("Ammo"), strict=True):
        if a.get("name") != b.get("name"):
            raise SystemExit("Ammo order/name changed")
        if a.find("Params/ArmorPenetration") is None:
            if b.find("Params/ArmorPenetration") is not None:
                raise SystemExit("ArmorPenetration added")
            continue
        old = a.find("Params/ArmorPenetration")
        new = b.find("Params/ArmorPenetration")
        for attr in ("start", "end"):
            expected = mapped(old.get(attr))
            if new.get(attr) != expected:
                raise SystemExit(f"unexpected AP value {a.get('name')} {attr}: {new.get(attr)} != {expected}")
        if "".join(new.keys()) != "".join(old.keys()):
            raise SystemExit("ArmorPenetration attribute list changed")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--source-dir", type=Path, default=DEFAULT_SOURCE)
    parser.add_argument("--output-dir", type=Path, default=DEFAULT_OUTPUT)
    parser.add_argument("--check", action="store_true", help="verify existing output instead of rewriting")
    args = parser.parse_args()
    args.output_dir.mkdir(parents=True, exist_ok=True)
    grand = Counter()
    for filename in FILES:
        source = (args.source_dir / filename).read_bytes()
        result, ammo_count, changed_ammo, counts = transform(source)
        if args.check:
            target = (args.output_dir / filename).read_bytes()
            if target != result:
                raise SystemExit(f"{filename}: stale or modified output")
        else:
            (args.output_dir / filename).write_bytes(result)
            target = result
        verify(source, target)
        grand.update(counts)
        print(f"{filename}: {ammo_count} ammo, {len(changed_ammo)} ammo / {sum(counts.values())} AP attrs changed")
    print("mapping changes (old -> new):")
    for (old, new), n in sorted(grand.items(), key=lambda item: int(item[0][0])):
        print(f"  {old} -> {new}: {n}")


if __name__ == "__main__":
    main()
