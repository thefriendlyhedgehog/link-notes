#!/usr/bin/env python3
"""Pack chest data for the overlay and the mod flag list for the bridge.

  build_chests.py --bin overlay/data/chests.bin     chest table embedded in the overlay
  build_chests.py --flags-h bridge/build/mod_flags.h  mod flags the bridge looks for in the save

The dataset has no general list of base-game chests. The base-game chests it does
have are the ones holding Old Maps and Sage's Wills.
"""
from __future__ import annotations

import argparse
import json
import struct
from pathlib import Path

DATA = Path(__file__).resolve().parents[2] / "server" / "data"
LAYERS = {"surface": 0, "sky": 1, "depths": 2}
STOCK_CATS = ("old_map", "sages_will")
MAX_FLAGS = 64

HEADER = struct.Struct("<4sHHHHI")       # magic, chests, mods, flags, 0, string bytes
CHEST = struct.Struct("<Q3fIIBBBB")      # guid, x, y, z, name, note, mod, layer, added, 0
MOD = struct.Struct("<IHH")              # name, first flag, flag count


def load(data: Path = DATA) -> tuple[list[dict], list[dict]]:
    """Return (mods, chests); mod 0 is the base game and has no flags."""
    overlay = json.loads((data / "mods.json").read_text(encoding="utf-8"))
    stock = json.loads((data / "items.json").read_text(encoding="utf-8"))
    mods = [{"id": "", "name": "Base game", "flags": []}] + overlay["mods"]
    index = {m["id"]: i for i, m in enumerate(mods)}
    chests = [{**c, "mod": 0} for c in stock if c["cat"] in STOCK_CATS]
    chests += [{**c, "mod": index[c["mod"]]} for c in overlay["items"]]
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


def pack(mods: list[dict], chests: list[dict]) -> bytes:
    strings = bytearray(b"\0")
    seen = {"": 0}

    def text(s: str) -> int:
        if s not in seen:
            seen[s] = len(strings)
            strings.extend(s.encode("utf-8") + b"\0")
        return seen[s]

    chest_rows = b"".join(
        CHEST.pack(int(c["guid"]), c["x"], c["y"], c["z"], text(c["name"]), text(c.get("note", "")),
                   c["mod"], LAYERS[c["layer"]], 1 if c.get("added") else 0, 0)
        for c in chests)
    mod_rows, first = b"", 0
    for m in mods:
        mod_rows += MOD.pack(text(m["name"]), first, len(m["flags"]))
        first += len(m["flags"])
    flags = all_flags(mods)
    head = HEADER.pack(b"LNCH", len(chests), len(mods), len(flags), 0, len(strings))
    return head + chest_rows + mod_rows + struct.pack(f"<{len(flags)}I", *flags) + bytes(strings)


def flags_header(mods: list[dict]) -> str:
    rows = "\n".join(f"    {f}u," for f in all_flags(mods))
    return ("/* Generated from server/data/mods.json by overlay/tools/build_chests.py. */\n"
            f"static const u32 k_mod_flags[] = {{\n{rows}\n}};\n")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--bin", type=Path)
    ap.add_argument("--flags-h", type=Path)
    args = ap.parse_args()
    mods, chests = load()
    for path, body in ((args.bin, pack(mods, chests)), (args.flags_h, flags_header(mods).encode())):
        if path:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(body)
            print(f"{path}: {len(body)} bytes")


if __name__ == "__main__":
    main()
