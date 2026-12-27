#!/usr/bin/env python3
"""Pack chest data for the overlay and the mod flag list for the bridge.

  build_chests.py --bin overlay/data/chests.bin     chest table embedded in the overlay
  build_chests.py --flags-h bridge/build/mod_flags.h  mod flags the bridge looks for in the save

The dataset has no general list of base-game chests. The base-game chests it does
have are the ones holding Old Maps and Sage's Wills. Addison's signs are in the table
too: the game remembers a finished sign the same way as an opened chest.
"""
from __future__ import annotations

import argparse
import json
import struct
from pathlib import Path

DATA = Path(__file__).resolve().parents[2] / "server" / "data"
CAVES = Path(__file__).resolve().parents[1] / "caves.json"  # the space inside caves, in quarter metres
LAYERS = {"surface": 0, "sky": 1, "depths": 2}
STOCK_CATS = ("old_map", "sages_will", "addison_sign")
KINDS = ("all", "outfit", "weapon", "old_map", "sages_will", "other", "addison_sign")  # sections in the overlay, see chests::Kind
MAX_FLAGS = 64
MAX_NEEDS = 8       # LN_MAX_NEEDS
MAX_CHESTS = 1024   # LN_MAX_CHESTS

HEADER = struct.Struct("<4sHHHHIHH")     # magic, chests, mods, flags, needs, string bytes, boxes, 0
CHEST = struct.Struct("<Q3fIIBBBBI6fHH")   # guid, x, y, z, name, note, mod, layer, added (base game: the mod that moves it), need (1 = first),
                                         # cave or temple name, two entrances (all 0 = none),
                                         # first box and number of boxes that fill its cave
BOX = struct.Struct("<6h")               # x, y, z from and to, in quarter metres
MOD = struct.Struct("<IHH")              # name, first flag, flag count
NEED_VALUES = 7
NEED = struct.Struct(f"<{1 + NEED_VALUES}I")  # quest flag, values that let the chest appear


def load(data: Path = DATA) -> tuple[list[dict], list[dict]]:
    """Return (mods, chests); mod 0 is the base game and has no flags."""
    overlay = json.loads((data / "mods.json").read_text(encoding="utf-8"))
    stock = json.loads((data / "items.json").read_text(encoding="utf-8"))
    mods = [{"id": "", "name": "Base game", "flags": []}] + overlay["mods"]
    index = {m["id"]: i for i, m in enumerate(mods)}
    chests = [{**c, "mod": 0} for c in stock if c["cat"] in STOCK_CATS]
    chests += [{**c, "mod": index[c["mod"]]} for c in overlay["items"]]
    # Old maps and Sage's Wills that a mod put in another chest: a row of that mod with the new
    # place, and the base-game row says which mod empties it (see chests::unopened).
    by_id = {c["id"]: c for c in chests if c["mod"] == 0}
    for m in overlay.get("moved", []):
        old = by_id[m["id"]]
        if old.get("moved_by"):
            raise SystemExit(f"{m['id']}: two mods move it")
        chests.append({**old, **m, "mod": index[m["mod"]]})
        old["moved_by"] = index[m["mod"]]
    for c in chests:
        if c["rule"] != "guid":
            raise SystemExit(f"{c['id']}: rule {c['rule']!r} is not supported by the overlay")
    # A mod may refill a base-game chest, which gives two rows for one chest (see chests::unopened).
    if len({(c["guid"], c["mod"] == 0) for c in chests}) != len(chests):
        raise SystemExit("two chests of the same kind share a guid")
    return mods, chests


def all_flags(mods: list[dict]) -> list[int]:
    flags = [int(f) for m in mods for f in m["flags"]]
    if len(flags) > MAX_FLAGS:
        raise SystemExit(f"{len(flags)} mod flags, the bridge file holds {MAX_FLAGS}")
    return flags


def all_needs(chests: list[dict]) -> list[tuple[int, ...]]:
    """What some chests wait for: (quest flag, values..., 0...)."""
    out: list[tuple[int, ...]] = []
    for c in chests:
        if n := need_row(c):
            if n not in out:
                out.append(n)
    if len(out) > MAX_NEEDS or len(chests) > MAX_CHESTS:
        raise SystemExit("more chests or quest flags than the bridge can report")
    return out


def need_row(c: dict) -> tuple[int, ...] | None:
    if not c.get("need"):
        return None
    values = c["need"]["values"]
    if not 0 < len(values) <= NEED_VALUES:
        raise SystemExit(f"{c['id']}: 1 to {NEED_VALUES} quest values fit")
    return (c["need"]["flag"], *values, *[0] * (NEED_VALUES - len(values)))


def kind(c: dict) -> int:
    if c["cat"] == "outfit_chest":
        return KINDS.index("outfit")
    if c["cat"] in STOCK_CATS:
        return KINDS.index(c["cat"])
    return KINDS.index("weapon" if c.get("internal", "").startswith("Weapon_") else "other")


def entrances(c: dict) -> list[float]:
    doors = [v for door in (c.get("way") or {}).get("in", [])[:2] for v in door]
    return doors + [0.0] * (6 - len(doors))


def table_id(chests: list[dict]) -> int:
    """Same as chests::Table::id: FNV-1a over the GUID words, then the quest flags."""
    words = [w for c in chests for w in (int(c["guid"]) & 0xFFFFFFFF, int(c["guid"]) >> 32)]
    h = 0x811C9DC5
    for w in words + [n[0] for n in all_needs(chests)]:
        h = (h ^ w) * 0x01000193 & 0xFFFFFFFF
    return h


def pack(mods: list[dict], chests: list[dict]) -> bytes:
    strings = bytearray(b"\0")
    seen = {"": 0}

    def text(s: str) -> int:
        if s not in seen:
            seen[s] = len(strings)
            strings.extend(s.encode("utf-8") + b"\0")
        return seen[s]

    needs = all_needs(chests)
    boxes: list[list[int]] = []
    inside = {"": (0, 0)}
    for name, rows in json.loads(CAVES.read_text(encoding="utf-8")).items():
        inside[name] = (len(boxes), len(rows))
        boxes += rows
    chest_rows = b"".join(
        CHEST.pack(int(c["guid"]), c["x"], c["y"], c["z"], text(c["name"]), text(c.get("note", "")),
                   c["mod"], LAYERS[c["layer"]], c.get("moved_by", 0) or (1 if c.get("added") else 0),
                   needs.index(need_row(c)) + 1 if c.get("need") else 0,
                   text((c.get("way") or {}).get("name", "")), *entrances(c),
                   *inside.get((c.get("way") or {}).get("name", ""), (0, 0)))
        for c in chests)
    mod_rows, first = b"", 0
    for m in mods:
        mod_rows += MOD.pack(text(m["name"]), first, len(m["flags"]))
        first += len(m["flags"])
    flags = all_flags(mods)
    head = HEADER.pack(b"LNCH", len(chests), len(mods), len(flags), len(needs), len(strings), len(boxes), 0)
    return head + chest_rows + mod_rows + struct.pack(f"<{len(flags)}I", *flags) + b"".join(NEED.pack(*n) for n in needs) + b"".join(BOX.pack(*b) for b in boxes) + bytes(map(kind, chests)) + bytes(strings)


def flags_header(mods: list[dict], chests: list[dict]) -> str:
    rows = "\n".join(f"    {f}u," for f in all_flags(mods))
    return ("/* Generated from server/data/mods.json by overlay/tools/build_chests.py. */\n"
            f"static const u32 k_mod_flags[] = {{\n{rows}\n}};\n"
            f"/* Same order as the overlay's chest table. */\n"
            f"#define LN_TABLE_ID {table_id(chests)}u\n"
            "static const u32 k_need_flags[] = {" + ", ".join(f"{n[0]}u" for n in all_needs(chests)) + "};\n"
            "static const u64 k_chest_guids[] = {\n" + "\n".join(f"    {c['guid']}ull," for c in chests) + "\n};\n")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--bin", type=Path)
    ap.add_argument("--flags-h", type=Path)
    args = ap.parse_args()
    mods, chests = load()
    for path, body in ((args.bin, pack(mods, chests)), (args.flags_h, flags_header(mods, chests).encode())):
        if path:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(body)
            print(f"{path}: {len(body)} bytes")


if __name__ == "__main__":
    main()
