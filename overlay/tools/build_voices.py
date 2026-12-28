#!/usr/bin/env python3
"""Pack Voice Memories for the Switch 2 overlay.

  build_voices.py --bin overlay/data/voices.bin

Format:
  Header (<4sHH): magic "LNVM", count, string pool byte length
  Records (<3fHHBBBB, 20 B each): x, y, z, name_off, place_off, layer, speaker, num, 0
  String pool: deduplicated null-terminated UTF-8 strings (offset 0 = "")
"""
from __future__ import annotations

import argparse
import json
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DATA = ROOT / "server" / "data"
LAYERS = {"surface": 0, "sky": 1, "depths": 2}
SPEAKERS = {"Rauru": 0, "Zelda": 1, "Master Kohga": 2}
MAX_VOICES = 256  # LN_MAX_VOICES
HEADER = struct.Struct("<4sHH")
RECORD = struct.Struct("<3fHHBBBB")


def load(data: Path = DATA) -> list[dict]:
    rows = json.loads((data / "voices.json").read_text(encoding="utf-8"))
    if len(rows) > MAX_VOICES:
        raise SystemExit(f"too many voices: {len(rows)} > {MAX_VOICES}")
    for i, r in enumerate(rows):
        if r["index"] != i:
            raise SystemExit(f"voice index mismatch at {i}: {r}")
        if r["layer"] not in LAYERS or r["speaker"] not in SPEAKERS:
            raise SystemExit(f"unknown layer or speaker in {r}")
    return rows


def pack(rows: list[dict]) -> bytes:
    pool = bytearray(b"\x00")
    offsets: dict[str, int] = {"": 0}

    def intern(s: str) -> int:
        if s in offsets:
            return offsets[s]
        off = len(pool)
        if off > 0xFFFF:
            raise SystemExit("voice string pool exceeded uint16 offset")
        offsets[s] = off
        pool.extend(s.encode("utf-8"))
        pool.append(0)
        return off

    body = bytearray()
    for r in rows:
        name_off = intern(r["name"])
        place_off = intern(r["place"])
        body.extend(RECORD.pack(
            float(r["x"]),
            float(r["y"]),
            float(r["z"]),
            name_off,
            place_off,
            LAYERS[r["layer"]],
            SPEAKERS[r["speaker"]],
            int(r["num"]),
            0,
        ))
    return HEADER.pack(b"LNVM", len(rows), len(pool)) + bytes(body) + bytes(pool)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--bin", type=Path, required=True)
    ap.add_argument("--data", type=Path, default=DATA)
    args = ap.parse_args()
    body = pack(load(args.data))
    args.bin.parent.mkdir(parents=True, exist_ok=True)
    args.bin.write_bytes(body)
    print(f"{args.bin}: {len(body)} bytes")


if __name__ == "__main__":
    main()
