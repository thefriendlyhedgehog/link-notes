#!/usr/bin/env python3
"""Pack the koroks for the overlay and the list of their flags for the bridge.

  build_koroks.py --bin overlay/data/koroks.bin        table embedded in the overlay
  build_koroks.py --flags-h bridge/build/korok_flags.h  flags the bridge reports, in the same order

Hidden koroks come first, each group sorted by flag.
"""
from __future__ import annotations

import argparse
import json
import struct
from pathlib import Path

import build_chests

MAX_KOROKS = 1024  # LN_MAX_KOROKS
HEADER = struct.Struct("<4sHH")     # magic, hidden koroks, koroks who want to reach a friend
PLACE = struct.Struct("<3fII")      # x, y, z, flag, layer


def load(data: Path = build_chests.DATA) -> tuple[list[dict], list[dict]]:
    """(hidden koroks: flag is on when found, friends: flag has the value "Clear")"""
    items = json.loads((data / "items.json").read_text(encoding="utf-8"))
    out = []
    for cat, rule in (("hidden_korok", "nonzero"), ("carry_korok", "clear")):
        rows = sorted((i for i in items if i["cat"] == cat), key=lambda i: i["hash"])
        if any(i["rule"] != rule for i in rows) or len({i["hash"] for i in rows}) != len(rows):
            raise SystemExit(f"{cat}: unexpected flags")
        out.append(rows)
    if len(out[0]) + len(out[1]) > MAX_KOROKS:
        raise SystemExit("more koroks than the bridge can report")
    return out[0], out[1]


def table_id(hidden: list[dict], friends: list[dict]) -> int:
    """Same as koroks::Table::id."""
    h = 0x811C9DC5
    for i in hidden + friends:
        h = (h ^ i["hash"]) * 0x01000193 & 0xFFFFFFFF
    return h


def pack(hidden: list[dict], friends: list[dict]) -> bytes:
    return HEADER.pack(b"LNKR", len(hidden), len(friends)) + b"".join(
        PLACE.pack(i["x"], i["y"], i["z"], i["hash"], build_chests.LAYERS[i["layer"]]) for i in hidden + friends)


def flags_header(hidden: list[dict], friends: list[dict]) -> str:
    rows = lambda v: "\n".join(f"    {i['hash']}u," for i in v)
    return ("/* Generated from server/data/items.json by overlay/tools/build_koroks.py. Both lists are sorted. */\n"
            f"#define LN_KOROK_TABLE_ID {table_id(hidden, friends)}u\n"
            f"static const u32 k_korok_hidden[] = {{\n{rows(hidden)}\n}};\n"
            f"static const u32 k_korok_friends[] = {{\n{rows(friends)}\n}};\n")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--bin", type=Path)
    ap.add_argument("--flags-h", type=Path)
    args = ap.parse_args()
    koroks = load()
    for path, body in ((args.bin, pack(*koroks)), (args.flags_h, flags_header(*koroks).encode())):
        if path:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(body)
            print(f"{path}: {len(body)} bytes")


if __name__ == "__main__":
    main()
