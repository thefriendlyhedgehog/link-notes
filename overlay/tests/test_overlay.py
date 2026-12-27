#!/usr/bin/env python3
"""Check the bridge's state writer and the overlay's list against save_parser.py.

  python3 overlay/tests/test_overlay.py [JKSV backup .zip or folder of them ...]

Without a backup only the made-up saves are checked.
"""
from __future__ import annotations

import json
import math
import re
import struct
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.path[:0] = [str(REPO / "server"), str(REPO / "server" / "tests"), str(HERE.parent / "tools")]

import build_chests  # noqa: E402
import save_parser as sp  # noqa: E402
from test_parser import build_synthetic_save  # noqa: E402

DIRS = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"]
SLOT = re.compile(r"(?:^|/)(01/)?slot_0(\d)/progress\.sav$")


def compile_tools(tmp: Path) -> None:
    mods, chests = build_chests.load()
    caves = json.loads(build_chests.CAVES.read_text())
    for c in chests:
        if (c.get("way") or {}).get("in"):
            at = [4 * c[k] for k in "xyz"]
            assert any(all(b[k] <= at[k] <= b[k + 3] for k in range(3)) for b in caves[c["way"]["name"]]), c["name"]
    (tmp / "chests.bin").write_bytes(build_chests.pack(mods, chests))
    (tmp / "mod_flags.h").write_text(build_chests.flags_header(mods, chests))
    src = (REPO / "bridge" / "bridge.c").read_text()
    (tmp / "save_scan.inc").write_text(src.split("/* [save-scan] */")[1].split("/* [/save-scan] */")[0])
    inc = [f"-I{tmp}", f"-I{REPO / 'bridge'}", f"-I{HERE.parent / 'source'}"]
    san = ["-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-Wall", "-Wextra", "-Werror"]
    subprocess.run(["cc", *san, *inc, str(HERE / "state_writer.c"), "-o", str(tmp / "writer")], check=True)
    subprocess.run(["c++", "-std=c++20", *san, *inc, str(HERE / "dump.cpp"), "-o", str(tmp / "dump")], check=True)
    subprocess.run(["c++", "-std=c++20", *san, *inc, str(HERE / "test_guide.cpp"), "-o", str(tmp / "guide")], check=True)
    subprocess.run([tmp / "guide"], check=True)
    subprocess.run(["c++", "-std=c++20", *san, *inc, str(HERE / "live_flags.cpp"), "-o", str(tmp / "live")], check=True)


def dump(tmp: Path, *args: object) -> tuple[list[str], dict[str, bool], list[list[str]]]:
    out = subprocess.run([tmp / "dump", tmp / "chests.bin", tmp / "state.bin", *map(str, args)],
                         check=True, capture_output=True, text=True).stdout
    rows = [line.split("\t") for line in out.splitlines()]
    return (rows[0][1:], {r[1]: r[2] == "1" for r in rows if r[0] == "M"}, [r[1:] for r in rows if r[0] == "C"])


def expected(raw: bytes, mods: list[dict], chests: list[dict], at, layer=None) -> tuple[dict[str, bool], list[tuple]]:
    table, off = sp.read_table(raw)
    guids = sp.read_guids(raw, off)
    overlay = sp.load_mods(build_chests.DATA / "mods.json")
    status, _ = sp.evaluate_mods(overlay, table, guids)
    on = {"Base game": True, **{m["name"]: m["detected"] for m in status}}
    live = [c for c in chests if on[mods[c["mod"]]["name"]] and int(c["guid"]) not in guids]
    live = [c for c in live if not c.get("need") or table.get(c["need"]["flag"]) in c["need"]["values"]]
    taken = {c["guid"] for c in live if c["mod"]}
    detected = {m["id"] for m in status if m["detected"]}
    moved = {m["id"] for m in overlay["moved"] if m["mod"] in detected}
    live = [c for c in live if c["mod"] or (c["guid"] not in taken and c["id"] not in moved)]
    # Every old map and Sage's Will that the app still wants is listed once, where the app shows it.
    items = [i for i in sp.move_items(sp.load_items(build_chests.DATA / "items.json"), overlay, status)
             if i["cat"] in build_chests.STOCK_CATS and int(i["guid"]) not in guids]
    key = lambda c: (c["id"], c["guid"], c["x"], c["y"], c["z"])
    assert sorted(map(key, items)) == sorted(key(c) for c in live if c["cat"] in build_chests.STOCK_CATS)
    if layer is not None:
        live = [c for c in live if build_chests.LAYERS[c["layer"]] == layer]
    rows = []
    for c in live:
        d = math.dist(at, (c["x"], c["y"], c["z"]))
        turn = math.degrees(math.atan2(c["x"] - at[0], at[2] - c["z"])) % 360
        rows.append((c["guid"], c["name"], d, DIRS[round(turn / 45) % 8]))
    return on, sorted(rows, key=lambda r: r[2])


def check(tmp: Path, raw: bytes, where: tuple[int, int], label: str) -> None:
    mount = tmp / "mount"
    sub = mount / ("01" if where[0] else ".") / f"slot_0{where[1]}"
    sub.mkdir(parents=True, exist_ok=True)
    sav = sub / "progress.sav"
    raw = raw.ljust(0x2000, b"\0")  # the bridge skips files too small to be a save
    sav.write_bytes(raw)
    subprocess.run([tmp / "writer", mount, tmp / "state.bin"], check=True)
    sav.unlink()

    mods, chests = build_chests.load()
    table, off = sp.read_table(raw)
    pos = struct.unpack_from("<3f", raw, table[sp.SAVE_POS_HASH])
    for at, layer in ((pos, None), (pos, 2), ((-1900.0, 1200.0, 2300.0), None), ((0.0, -500.0, 0.0), None)):
        args = [] if at is pos and layer is None else [*at, *([] if layer is None else [layer])]
        head, on, got = dump(tmp, *args)
        want_on, want = expected(raw, mods, chests, at, layer)
        assert [int(v) for v in head[:4]] == [*where, table[sp.PLAYTIME_HASH], len(sp.read_guids(raw, off))], head
        assert on == want_on, (on, want_on)
        assert {r[0] for r in got} == {r[0] for r in want} and len(got) == len(want), label
        by_id = {r[0]: r for r in want}
        assert [float(r[4]) for r in got] == sorted(float(r[4]) for r in got), "not nearest first"
        for g in got:
            w = by_id[g[0]]
            assert g[1] == w[1] and abs(float(g[4]) - w[2]) < 0.05 and g[5] == w[3], (g, w)
        if at is pos and layer is None:
            print(f"ok {label}: {len(got)} unopened; nearest " +
                  "; ".join(f"{g[1]} {float(g[4]):.0f}m {g[5]}" for g in got[:3]))


def main() -> None:
    zips = [z for a in map(Path, sys.argv[1:]) for z in (sorted(a.glob("*.zip")) if a.is_dir() else [a])]
    with tempfile.TemporaryDirectory() as d:
        tmp = Path(d)
        compile_tools(tmp)
        mods, chests = build_chests.load()

        base = [(sp.PLAYTIME_HASH, 100)]
        check(tmp, build_synthetic_save(base, [], (1.0, 2.0, 3.0)), (0, 0), "no mods, nothing opened")
        zgw = next(i for i, m in enumerate(mods) if m["id"] == "zgw")
        added = next(int(c["guid"]) for c in chests if c["mod"] == zgw)
        check(tmp, build_synthetic_save(base, [added], (1.0, 2.0, 3.0)), (1, 5), "mod found by an opened chest")
        flags = [(f, 0) for f in build_chests.all_flags(mods)]
        check(tmp, build_synthetic_save(base + flags, sorted({int(c["guid"]) for c in chests}), (1.0, 2.0, 3.0)), (0, 3), "everything opened")
        done = list({c["need"]["flag"]: c["need"]["values"][-1] for c in chests if c.get("need")}.items())
        check(tmp, build_synthetic_save(base + flags + done, [], (1.0, 2.0, 3.0)), (1, 1), "quests done, nothing opened")
        subprocess.run([tmp / "live", tmp / "chests.bin", tmp / "state.bin"], check=True)
        many = list(range(1, 5001))  # GUID list spans several read blocks
        filler = [(0x10000000 + i, 0) for i in range(6000)]
        check(tmp, build_synthetic_save(filler + base + flags, many, (-5.0, -400.0, 9.0)), (1, 2), "long tables")

        whole = (tmp / "state.bin").read_bytes()
        for bad in (whole[:-8], whole[:100], b"", b"\0" * 368 + whole[368:], whole[:400] + b"\1" + whole[401:]):
            (tmp / "state.bin").write_bytes(bad)
            rc = subprocess.run([tmp / "dump", tmp / "chests.bin", tmp / "state.bin"], capture_output=True).returncode
            assert rc == 3, "a damaged state file was accepted"
        print("ok damaged state files are refused")

        for z in zips:
            with zipfile.ZipFile(z) as zf:
                names = [(m, n) for n in zf.namelist() if (m := SLOT.search(n))]
                assert names, f"no saves in {z}"
                for m, n in names:
                    where = (1 if m.group(1) else 0, int(m.group(2)))
                    check(tmp, zf.read(n), where, f"Save Slot {where[0] + 1} slot_0{where[1]}")
        if not zips:
            print("no backup given: real saves not checked")
    print("all passed")


if __name__ == "__main__":
    main()
