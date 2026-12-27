#!/usr/bin/env python3
"""Pack the quests for the overlay and the list of their flags for the bridge.

  build_quests.py --bin overlay/data/quests.bin        quest table embedded in the overlay
  build_quests.py --flags-h bridge/build/quest_flags.h  flags the bridge reports, in the same order

Quests, places and rules come from server/data/quests.json, what to do in each step from
server/public/quest_guide.json.
"""
from __future__ import annotations

import argparse
import json
import re
import struct
from pathlib import Path

import build_chests

SERVER = Path(__file__).resolve().parents[2] / "server"
KINDS = ("main", "adventure", "shrine", "side")
OPS = {"on": 0, "in": 1, "not": 2, "and": 3, "or": 4}
MAX_QUESTS = 320  # LN_MAX_QUESTS
MAX_WATCH = 512   # LN_MAX_WATCH
NONE = 0xFFFF
RULE_VALUES = 4

HEADER = struct.Struct("<4s6HI")          # magic; progress flags, all flags, quests, steps, places, rules; string bytes
QUEST = struct.Struct("<IIIIHHHHBBBBBBBx")  # name, name with a mod, mod it is from, who starts it; its flag, first step, first start,
                                          # first part; numbers of steps, starts and parts; first and last step with parts; kind; renaming mod
STEP = struct.Struct("<IIHBBB3x")          # value, what to do; first place; number of places, step as shown, steps as shown
PLACE = struct.Struct("<3fIIHHHBB")        # x, y, z, name, when; first rule, flag that says it is done, quest it is; number of rules, layer
RULE = struct.Struct(f"<BBH{RULE_VALUES}I")  # what to do, number of values, flag, values


def load(server: Path = SERVER) -> tuple[list[dict], dict[str, list[str]]]:
    quests = json.loads((server / "data" / "quests.json").read_text(encoding="utf-8"))
    guide = json.loads((server / "public" / "quest_guide.json").read_text(encoding="utf-8"))
    return quests, guide


def watched(quests: list[dict]) -> tuple[list[int], list[int]]:
    """The quests' progress flags, and the on/off flags their places depend on. Both sorted, for the bridge."""
    steps = sorted(q["flag"] for q in quests)
    known = set(steps)
    other = {p["flag"] for q in quests for p in q.get("parts", {}).get("all", []) if "flag" in p}
    for q in quests:
        for t in (t for at in q["steps"].values() for t in at):
            other |= {r[1] for r in t.get("off", []) if isinstance(r, list) and r[1] not in known}
    if len(steps) > MAX_QUESTS or len(steps) + len(other) > MAX_WATCH or len(known) != len(steps):
        raise SystemExit("more quest flags than the bridge can report")
    return steps, sorted(other)


def table_id(quests: list[dict]) -> int:
    """Same as quests::Table::id."""
    h = 0x811C9DC5
    for flags in watched(quests):
        for w in flags:
            h = (h ^ w) * 0x01000193 & 0xFFFFFFFF
    return h


def shown_steps(q: dict, lines: list[str]) -> list[int]:
    """The number each step has on screen: like the app, steps that only count up are one."""
    same = [re.sub(r"^\d+ of \d+ (given|done)\. ", "", x) for x in lines] or [""] * len(q["order"])
    out = [1]
    for a, b in zip(same, same[1:]):
        out.append(out[-1] + (not a or a != b))
    return out


def pack(quests: list[dict], guide: dict[str, list[str]]) -> bytes:
    strings, seen = bytearray(b"\0"), {"": 0}

    def text(s: str) -> int:
        if s not in seen:
            seen[s] = len(strings)
            strings.extend(s.encode("utf-8") + b"\0")
        return seen[s]

    mods = [m["id"] for m in build_chests.load()[0]]
    steps_f, other = watched(quests)
    at_flag = {f: i for i, f in enumerate(steps_f + other)}
    index = {q["id"]: i for i, q in enumerate(quests)}
    rules, places, steps, rows = [], [], [], []

    def add_place(t: dict) -> None:
        off = t.get("off", [])
        first = len(rules)
        for r in off:
            op = r if isinstance(r, str) else r[0]
            values = r[2] if op == "in" else []
            if len(values) > RULE_VALUES:
                raise SystemExit("too many values in a rule")
            rules.append(RULE.pack(OPS[op], len(values), 0 if isinstance(r, str) else at_flag[r[1]], *values, *[0] * (RULE_VALUES - len(values))))
        places.append(PLACE.pack(t["x"], t["y"], t["z"], text(t.get("name", "")), text(t.get("when", "")), first,
                                 at_flag[t["flag"]] if "flag" in t else NONE, index[t["quest"]] if "quest" in t else NONE,
                                 len(off), build_chests.LAYERS[t["layer"]]))

    for q in quests:
        lines = guide.get(q["id"], [])
        shown = shown_steps(q, lines)
        first_step = len(steps)
        for i, value in enumerate(q["order"]):
            first, at = len(places), q["steps"].get(str(value), [])
            for t in at:
                add_place(t)
            steps.append(STEP.pack(value, text(lines[i] if lines else ""), first, len(at), shown[i], shown[-1]))
        start = len(places)
        for t in q["start"]["at"]:
            add_place(t)
        parts = q.get("parts", {"first": 0, "last": 0, "all": []})
        first_part = len(places)
        for t in parts["all"]:
            add_place(t)
        names = list(q.get("names", {}).items())
        if len(names) > 1:
            raise SystemExit(f"{q['id']}: two mods rename it")
        mod, name = names[0] if names else ("", "")
        rows.append(QUEST.pack(text(q["name"]), text(name), text(q.get("mod", "")), text(q["start"].get("who", "")),
                               at_flag[q["flag"]], first_step, start, first_part,
                               len(q["order"]), len(q["start"]["at"]), len(parts["all"]), parts["first"], parts["last"],
                               KINDS.index(q["kind"]), mods.index(mod)))
    head = HEADER.pack(b"LNQT", len(steps_f), len(at_flag), len(rows), len(steps), len(places), len(rules), len(strings))
    return head + struct.pack(f"<{len(at_flag)}I", *steps_f, *other) + b"".join(rows + steps + places + rules) + bytes(strings)


def flags_header(quests: list[dict]) -> str:
    steps, other = watched(quests)
    rows = lambda v: "\n".join(f"    {f}u," for f in v)
    return ("/* Generated from server/data/quests.json by overlay/tools/build_quests.py. Both lists are sorted. */\n"
            f"#define LN_QUEST_TABLE_ID {table_id(quests)}u\n"
            f"static const u32 k_quest_flags[] = {{\n{rows(steps)}\n}};\n"
            f"static const u32 k_quest_switches[] = {{\n{rows(other)}\n}};\n")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--bin", type=Path)
    ap.add_argument("--flags-h", type=Path)
    args = ap.parse_args()
    quests, guide = load()
    for path, body in ((args.bin, pack(quests, guide)), (args.flags_h, flags_header(quests).encode())):
        if path:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(body)
            print(f"{path}: {len(body)} bytes")


if __name__ == "__main__":
    main()
