#!/usr/bin/env python3
"""Check the bridge's state writer and the overlay's list against save_parser.py.

  python3 overlay/tests/test_overlay.py [JKSV backup .zip or folder of them ...]

Without a backup only the made-up saves are checked.
"""
from __future__ import annotations

import json
import math
import random
import re
import struct
import subprocess
import sys
import tempfile
import zipfile
from concurrent.futures import ThreadPoolExecutor
from itertools import count
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.path[:0] = [str(REPO / "server"), str(REPO / "server" / "tests"), str(HERE.parent / "tools")]

import build_chests  # noqa: E402
import build_koroks  # noqa: E402
import build_quests  # noqa: E402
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
    quests, guide = build_quests.load()
    (tmp / "quests.bin").write_bytes(build_quests.pack(quests, guide))
    (tmp / "quest_flags.h").write_text(build_quests.flags_header(quests))
    (tmp / "koroks.bin").write_bytes(build_koroks.pack(*build_koroks.load()))
    (tmp / "korok_flags.h").write_text(build_koroks.flags_header(*build_koroks.load()))
    src = (REPO / "bridge" / "bridge.c").read_text()
    (tmp / "save_scan.inc").write_text(src.split("/* [save-scan] */")[1].split("/* [/save-scan] */")[0])
    inc = [f"-I{tmp}", f"-I{REPO / 'bridge'}", f"-I{HERE.parent / 'source'}"]
    san = ["-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-Wall", "-Wextra", "-Werror"]
    subprocess.run(["cc", *san, *inc, str(HERE / "state_writer.c"), "-o", str(tmp / "writer")], check=True)
    subprocess.run(["c++", "-std=c++20", *san, *inc, str(HERE / "dump.cpp"), "-o", str(tmp / "dump")], check=True)
    subprocess.run(["c++", "-std=c++20", *san, *inc, str(HERE / "test_guide.cpp"), "-o", str(tmp / "guide")], check=True)
    subprocess.run([tmp / "guide"], check=True)
    subprocess.run(["c++", "-std=c++20", *san, *inc, str(HERE / "dump_quests.cpp"), "-o", str(tmp / "dumpq")], check=True)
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
        rows.append((c["guid"], c["name"], d, DIRS[round(turn / 45) % 8], build_chests.kind(c)))
    return on, sorted(rows, key=lambda r: r[2])


def check_quests(tmp: Path, raw: bytes, live: bool) -> dict[str, int]:
    """The overlay must say the same about every quest as the app does."""
    quests, guide = build_quests.load()
    out = subprocess.run([tmp / "dumpq", tmp / "chests.bin", tmp / "state.bin", tmp / "quests.bin", tmp / "koroks.bin", *(["live"] if live else [])],
                         check=True, capture_output=True, text=True).stdout
    koroks = []
    got, count = [], {"absent": 0, "waiting": 0, "ready": 0, "started": 0, "done": 0}
    for line in out.splitlines():
        kind, *r = line.split("\t")
        if kind == "Q":
            got.append({"name": r[0], "status": r[1], "mod": r[2], "who": r[3], "step": int(r[4]), "of": int(r[5]), "help": r[6], "at": [], "parts": []})
            count[r[1]] += 1
        elif kind == "K":
            koroks.append((*map(float, r[:3]), int(r[3]), r[4]))
        elif kind == "P":
            got[-1]["at"].append((*map(float, r[:3]), int(r[3]), r[4], r[5]))
        else:
            got[-1]["parts"].append((r[0], r[1] == "1"))
    table, off = sp.read_table(raw)
    status, _ = sp.evaluate_mods(sp.load_mods(build_chests.DATA / "mods.json"), table, sp.read_guids(raw, off))
    hidden, friends = build_koroks.load()
    left = [i for i in hidden + friends if not sp._eval_item(i, table, set())[0]]
    assert koroks == [(round(i["x"], 2), round(i["y"], 2), round(i["z"], 2), build_chests.LAYERS[i["layer"]], i["name"]) for i in left]
    count["koroks left"] = len(left)
    log = sp.quest_log(quests, table, status)
    want = {q["id"]: q for q in log["started"] + log["ready"]}
    assert len(got) == len(quests) and log["total"] == len(quests) - count["absent"]
    spot = lambda p, name="", when="": (*(round(p[k], 1) for k in "xyz"), build_chests.LAYERS[p["layer"]], name, when)
    for q, g in zip(quests, got):
        w = want.get(q["id"])
        assert (g["status"] in ("absent", "waiting")) == (w is None), (q["name"], g)
        if not w:
            continue
        assert g["name"] == w["name"] and g["mod"] == w.get("mod", ""), g
        assert g["status"] == ("ready" if w.get("start") else "done" if w["done"] else "started"), g
        at = []
        for p in w["at"]:
            own = want.get(p.get("quest"), {})
            under_way = not own.get("start") and not own.get("done") and own.get("at")
            at.append(spot(own["at"][0] if under_way else p, p.get("name", ""), p.get("when", "")))
        assert g["at"] == at, (g, at)
        if w.get("start"):
            assert g["who"] == w["who"]
            continue
        assert (g["step"], g["of"]) == (w["step"], w["of"]), (g, w)
        assert g["parts"] == [(p["name"], p["done"]) for p in w.get("parts", [])], g
        if g["status"] == "started" and g["step"] and q["id"] in guide:
            assert g["help"] == guide[q["id"]][g["step"] - 1]
    return count


def check(tmp: Path, raw: bytes, where: tuple[int, int], label: str) -> None:
    mount = tmp / "mount"
    sub = mount / ("01" if where[0] else ".") / f"slot_0{where[1]}"
    sub.mkdir(parents=True, exist_ok=True)
    sav = sub / "progress.sav"
    raw = raw.ljust(0x2000, b"\0")  # the bridge skips files too small to be a save
    sav.write_bytes(raw)
    subprocess.run([tmp / "writer", mount, tmp / "state.bin"], check=True)
    sav.unlink()
    found = check_quests(tmp, raw, False)
    assert check_quests(tmp, raw, True) == found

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
            assert g[1] == w[1] and abs(float(g[4]) - w[2]) < 0.05 and g[5] == w[3] and int(g[6]) == w[4], (g, w)
        if at is pos and layer is None:
            print(f"ok {label}: quests " + ", ".join(f"{n} {k}" for k, n in found.items() if n) + f"; {len(got)} unopened chests; nearest " +
                  "; ".join(f"{g[1]} {float(g[4]):.0f}m {g[5]}" for g in got[:3]))


def check_all(tmp: Path, jobs: list[tuple]) -> None:
    """Several saves at a time, each in a folder of its own."""
    def one(i: int, job: tuple) -> None:
        own = tmp / f"job{i}"
        own.mkdir()
        for name in ("chests.bin", "quests.bin", "koroks.bin", "writer", "dump", "dumpq"):
            (own / name).symlink_to(tmp / name)
        check(own, *job)

    with ThreadPoolExecutor(4) as pool:
        list(pool.map(one, count(), jobs))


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
        quests, _ = build_quests.load()
        rng = random.Random(1)
        jobs = []
        for i in range(40):  # every quest on any of its steps, with any of the on/off flags
            steps = [(q["flag"], rng.choice([sp.QUEST_NOT_READY, sp.QUEST_READY, sp.QUEST_COMPLETE, 5, *q["order"] * 2])) for q in quests if rng.random() < 0.9]
            switches = [(f, rng.randrange(2)) for f in build_quests.watched(quests)[1]]
            taken = {f for f, _ in steps + switches}
            hidden, friends = build_koroks.load()
            switches += [(k["hash"], rng.choice([0, 0, 1])) for k in hidden]
            switches += [(k["hash"], rng.choice([sp.STATUS_CLEAR, sp.STATUS_OPEN, 0])) for k in friends]
            jobs.append((build_synthetic_save([x for x in base + flags if x[0] not in taken] + steps + switches, [], (1.0, 2.0, 3.0)), (0, 1), f"quests {i}"))
        many = list(range(1, 5001))  # GUID list spans several read blocks
        filler = [(0x10000000 + i, 0) for i in range(6000)]
        check(tmp, build_synthetic_save(filler + base + flags, many, (-5.0, -400.0, 9.0)), (1, 2), "long tables")

        whole = (tmp / "state.bin").read_bytes()
        for bad in (whole[:-8], whole[:100], b"", b"\0" * 384 + whole[384:], whole[:400] + b"\1" + whole[401:]):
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
                    jobs.append((zf.read(n), where, f"Save Slot {where[0] + 1} slot_0{where[1]}"))
        check_all(tmp, jobs)
        if not zips:
            print("no backup given: real saves not checked")
    print("all passed")


if __name__ == "__main__":
    main()
