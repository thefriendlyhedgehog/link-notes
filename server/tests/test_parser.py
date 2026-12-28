"""Unit tests for save_parser.py using synthetic progress.sav and JKSV .zip buffers."""
from __future__ import annotations

import json
import io
import struct
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))

import save_parser  # noqa: E402


def build_synthetic_save(
    entries: list[tuple[int, int]],
    guids: list[int],
    player_pos: tuple[float, float, float] | None = None,
    version_id: int = 143,
) -> bytes:
    """Build a valid minimal TotK progress.sav binary for testing."""
    buf = bytearray(0x28)
    struct.pack_into("<II", buf, 0, save_parser.HEADER_MAGIC, version_id)

    # Reserve space for hash table + SaveTypeHash + player vec3 + guid array
    num_entries = len(entries) + (1 if player_pos else 0) + 1
    table_end = save_parser.TABLE_START + num_entries * 8
    pos_off = table_end
    guid_off = pos_off + (12 if player_pos else 0)

    for h, v in entries:
        buf.extend(struct.pack("<II", h, v))
    if player_pos:
        buf.extend(struct.pack("<II", save_parser.SAVE_POS_HASH, pos_off))
    buf.extend(struct.pack("<II", save_parser.SAVE_TYPE_HASH, guid_off))

    assert len(buf) == pos_off
    if player_pos:
        buf.extend(struct.pack("<3f", *player_pos))
    assert len(buf) == guid_off
    for g in guids:
        buf.extend(struct.pack("<Q", g))
    buf.extend(struct.pack("<Q", 0))
    return bytes(buf)


def test_parse_raw_and_zip() -> None:
    items = save_parser.load_items(ROOT / "data" / "items.json")
    assert len(items) > 2000, f"expected >2000 items, got {len(items)}"

    shrine = next(x for x in items if x["cat"] == "shrine")
    shrine_open = [x for x in items if x["cat"] == "shrine"][1]
    lightroot = next(x for x in items if x["cat"] == "lightroot")
    korok_h = next(x for x in items if x["cat"] == "hidden_korok")
    korok_c = next(x for x in items if x["cat"] == "carry_korok")
    sages_will = next(x for x in items if x["cat"] == "sages_will")
    addison = next(x for x in items if x["cat"] == "addison_sign")

    raw = build_synthetic_save(
        entries=[
            (save_parser.PLAYTIME_HASH, 3661),
            (save_parser.RUPEE_HASH, 4200),
            (shrine["hash"], save_parser.STATUS_CLEAR),
            (shrine_open["hash"], save_parser.STATUS_OPEN),
            (lightroot["hash"], save_parser.STATUS_OPEN),
            (korok_h["hash"], 1),
            (korok_c["hash"], save_parser.STATUS_CLEAR),
        ],
        guids=[int(sages_will["guid"]), int(addison["guid"])],
        player_pos=(-298.85, 123.9, -142.85),
    )

    res = save_parser.parse_save_bytes(raw, items)
    assert res["loaded"] is True
    assert res["stats"]["playtime_sec"] == 3661
    assert res["stats"]["rupees"] == 4200
    assert res["stats"]["korok_seeds"] == 3  # 1 hidden + 2 carry
    assert res["categories"]["shrine"]["done"] == 1
    assert res["categories"]["shrine"]["discovered"] == 1
    assert res["categories"]["lightroot"]["done"] == 1
    assert res["categories"]["sages_will"]["done"] == 1
    assert res["categories"]["addison_sign"]["done"] == 1
    assert res["player"] == {"x": -298.9, "y": 123.9, "z": -142.9, "layer": "surface"}
    assert shrine["id"] in res["done_ids"]
    assert shrine_open["id"] in res["discovered_ids"]

    # Verify JKSV .zip extraction selects slot_00/progress.sav
    zbuf = io.BytesIO()
    with zipfile.ZipFile(zbuf, "w") as zf:
        zf.writestr("slot_01/progress.sav", build_synthetic_save([], []))
        zf.writestr("slot_00/progress.sav", raw)
    zres = save_parser.parse_save_bytes(zbuf.getvalue(), items)
    assert zres["source_entry"] == "slot_00/progress.sav"
    assert zres["stats"]["korok_seeds"] == 3
    assert zres["categories"]["shrine"]["done"] == 1

    # Verify empty summary matches totals
    empty = save_parser.empty_summary(items)
    assert empty["loaded"] is False
    assert empty["stats"]["korok_seeds_total"] == 1000
    assert empty["categories"]["shrine"]["total"] == 152
    assert empty["categories"]["lightroot"]["total"] == 120
    print("All save_parser tests passed.")


def test_mod_overlay() -> None:
    items = save_parser.load_items(ROOT / "data" / "items.json")
    overlay = save_parser.load_mods(ROOT / "data" / "mods.json")
    mods = {m["id"]: m for m in overlay["mods"]}
    chests = overlay["items"]
    stock_ids = {x["id"] for x in items}
    assert chests and len({c["id"] for c in chests}) == len(chests)
    assert all(c["mod"] in mods and c["id"] not in stock_ids for c in chests)
    assert all(0 < int(c["guid"]) < 2**64 for c in chests)

    def status(**kw):
        res = save_parser.parse_save_bytes(build_synthetic_save(**kw), items, overlay)
        return res, {m["id"]: m for m in res["mods"]}

    stock, st = status(entries=[], guids=[])
    assert not any(m["detected"] or m["done"] for m in st.values())

    # One unique flag switches on only its own mod, and never touches base-game totals.
    for mid, mod in mods.items():
        res, st = status(entries=[(mod["flags"][0], 0)], guids=[])
        assert [k for k, m in st.items() if m["detected"]] == [mid]
        assert res["stats"] == stock["stats"] and res["medals"] == stock["medals"]

    # Opened chest above the signed 64-bit range; a mod-only chest also proves the mod.
    big = next(c for c in chests if int(c["guid"]) >= 2**63 and c.get("added"))
    res, st = status(entries=[], guids=[int(big["guid"])])
    assert big["id"] in res["done_ids"] and st[big["mod"]]["detected"] and st[big["mod"]]["done"] == 1

    # A stock chest that a mod refilled exists in every save, so it proves nothing.
    refilled = next(c for c in chests if not c.get("added"))
    res, st = status(entries=[], guids=[int(refilled["guid"])])
    assert not st[refilled["mod"]]["detected"]

    # Without the overlay file nothing changes.
    assert save_parser.load_mods(ROOT / "data" / "missing.json") == {"mods": [], "items": [], "moved": []}
    assert save_parser.parse_save_bytes(build_synthetic_save([], []), items)["mods"] == []
    print("Mod overlay tests passed.")


def test_quest_chests_and_stamps() -> None:
    items = save_parser.load_items(ROOT / "data" / "items.json")
    overlay = save_parser.load_mods(ROOT / "data" / "mods.json")
    waiting = [c for c in overlay["items"] if c.get("need")]
    assert waiting and all(c.get("note") for c in waiting)
    ids = {c["id"] for c in waiting}
    parse = lambda raw: save_parser.parse_save_bytes(raw, items, overlay)
    assert set(parse(build_synthetic_save([], []))["later_ids"]) == ids
    done = {c["need"]["flag"]: c["need"]["values"][-1] for c in waiting}
    assert parse(build_synthetic_save(list(done.items()), []))["later_ids"] == []
    first = waiting[0]
    assert first["id"] not in parse(build_synthetic_save([], [int(first["guid"])]))["later_ids"]

    # Stamps: slot 0 free, a star in the Depths, an unknown icon.
    raw = bytearray(build_synthetic_save([(h, 0) for h in (0x14D7F4C4, 0xF24FC2E7, 0xD2025694)], []))
    arrays = (struct.pack("<4I", 3, 0x7E3D1E46, 0x55511229, 1),
              struct.pack("<I6f", 3, 0, 0, -2265.25, 1907.5, 1, 1),
              struct.pack("<4I", 3, 0x24950135, 0xF0235D8D, 0x24950135))
    for i, a in enumerate(arrays):
        struct.pack_into("<I", raw, save_parser.TABLE_START + i * 8 + 4, len(raw))
        raw += a
    want = [{"icon": "star", "x": -2265.2, "z": 1907.5, "layer": "depths"}]
    assert parse(bytes(raw))["stamps"] == want, parse(bytes(raw))["stamps"]
    assert parse(bytes(raw[:-20]))["stamps"] == [] and parse(build_synthetic_save([], []))["stamps"] == []
    print("Quest chest and stamp tests passed.")


def test_moved_items() -> None:
    """An installed mod can put old maps and Sage's Wills in other chests; without it nothing changes."""
    items = save_parser.load_items(ROOT / "data" / "items.json")
    overlay = save_parser.load_mods(ROOT / "data" / "mods.json")
    stock = {i["id"]: i for i in items}
    moved = {m["id"]: m for m in overlay["moved"]}
    assert len(moved) == len(overlay["moved"]) > 0
    now = [str({**i, **moved.get(i["id"], {})}["guid"]) for i in items if i["cat"] in ("old_map", "sages_will")]
    assert len(set(now)) == len(now) == 51, "two items share a chest"
    move = moved["old_map_2074"]
    mod = next(m for m in overlay["mods"] if m["id"] == move["mod"])
    was, new = int(stock[move["id"]]["guid"]), int(move["guid"])
    for flags, guid, done in (([], was, True), ([], new, False), (mod["flags"][:1], was, False), (mod["flags"][:1], new, True)):
        got = save_parser.parse_save_bytes(build_synthetic_save([(f, 0) for f in flags], [guid]), items, overlay)
        assert (move["id"] in got["done_ids"]) == done, (flags, guid)
        assert got["categories"]["old_map"]["total"] == 31 and got["categories"]["old_map"]["done"] == done
    print("Moved item tests passed.")


def test_quest_log() -> None:
    h = save_parser.mmh3
    items = save_parser.load_items(ROOT / "data" / "items.json")
    quests = save_parser.load_quests(ROOT / "data" / "quests.json")
    by = {q["id"]: q for q in quests}
    assert len(by) == len(quests) and sum("mod" not in q for q in quests) == 253
    for q in quests:
        assert q["flag"] == h("Step_" + q["id"]) and q["name"] == q["name"].strip() != "", q["id"]
        assert q["kind"] in ("main", "adventure", "shrine", "side")
        for t in (t for at in q["steps"].values() for t in at):
            assert abs(t["x"]) <= 6000 and abs(t["z"]) <= 5000 and t["layer"] == save_parser.layer_at(t["y"]), (q["id"], t)
            save_parser._holds(t.get("off", [["on", 1]]), {})

    def log(**steps):
        raw = build_synthetic_save([(by[q]["flag"], h(v)) for q, v in steps.items()], [])
        got = save_parser.parse_save_bytes(raw, items, None, quests)["quests"]
        return got["total"], {q["id"]: q for q in got["started"]}

    assert log() == (0, {})
    total, got = log(HotSpringEgg="FindHotSpring", GoronPond="NotReady", AmberCollector="Ready", BuildHouse="Complete")
    assert total == 4 and set(got) == {"HotSpringEgg", "BuildHouse"}
    egg = got["HotSpringEgg"]
    assert egg["name"] == "Simmerstone Springs" and egg["kind"] == "side" and not egg["done"] and "mod" not in egg
    assert egg["at"] == by["HotSpringEgg"]["steps"][str(h("FindHotSpring"))] and len(egg["at"]) == 1
    assert got["BuildHouse"]["done"] and got["BuildHouse"]["at"] == []

    # Which step it is on, and the written help has a line for every step.
    assert (egg["step"], egg["of"]) == (1, 1) and got["BuildHouse"]["step"] == got["BuildHouse"]["of"] > 1
    assert log(HuntSalmon="Report")[1]["HuntSalmon"]["step"] == 2 and log(HuntSalmon="Nowhere")[1]["HuntSalmon"]["step"] == 0
    guide = json.loads((ROOT / "public" / "quest_guide.json").read_text(encoding="utf-8"))
    assert set(guide) == set(by)
    for q, lines in guide.items():
        assert len(lines) == len(by[q]["order"]) and all(x.strip() for x in lines), q

    # Eight villagers to visit: it leads to the ones who did not get anything yet.
    vote = by["Hateno_VillageMayorElection"]
    who = vote["parts"]["all"]
    assert len(who) == vote["parts"]["last"] == 8 < len(vote["order"])
    def visit(step, given):
        raw = build_synthetic_save([(vote["flag"], h(step))] + [(p["flag"], 1) for p in given], [])
        return save_parser.parse_save_bytes(raw, items, None, quests)["quests"]["started"][0]
    got_some = visit("Step07", who[2:])
    assert [t["name"] for t in got_some["at"]] == [p["name"] for p in who[:2]] and sum(p["done"] for p in got_some["parts"]) == 6
    assert "parts" not in visit("Step09", who) and "name" not in visit("Step09", who)["at"][0]

    # The regional quest leads to the regions that are not done yet.
    four = lambda **more: [t["name"] for t in log(SurveyOfFourVillages="2ndSageClear", **more)[1]["SurveyOfFourVillages"]["at"]]
    assert four() == ["Rito Village", "Goron City", "Gerudo Town", "Zora's Domain"]
    assert four(SageOfFire="Complete", SageOfWind="Complete", SageOfZora="GoToBossArea") == ["Gerudo Town", "Zora's Domain"]

    # What can be started, and where; a quest that still waits for something is not named.
    raw = build_synthetic_save([(by["HotSpringEgg"]["flag"], h("Ready")), (by["GoronPond"]["flag"], h("NotReady"))], [])
    now = save_parser.parse_save_bytes(raw, items, None, quests)["quests"]
    assert now["total"] == 2 and now["started"] == [] and [q["id"] for q in now["ready"]] == ["HotSpringEgg"]
    assert now["ready"][0]["now"] == save_parser.QUEST_READY  # with the flag, what a skipped start is called on the Switch
    assert now["ready"][0]["who"] == "Kima" and len(now["ready"][0]["at"]) == 1 and not now["ready"][0]["done"]
    assert sum(not q["start"]["at"] for q in quests) == 2
    for t in (t for q in quests for t in q["start"]["at"]):
        assert abs(t["x"]) <= 6000 and abs(t["z"]) <= 5000 and t["layer"] == save_parser.layer_at(t["y"]), t

    # Every such list: its steps exist, each part done takes it off, and with all done the quest's own place is left.
    lists = [q for q in quests if "parts" in q]
    assert len(lists) == 6
    for q in lists:
        parts, step = q["parts"], q["order"][q["parts"]["first"] - 1]
        assert 1 <= parts["first"] <= parts["last"] <= len(q["order"]) and len({p["name"] for p in parts["all"]}) == len(parts["all"])
        on = [(by[p["quest"]]["flag"], h("Complete")) if "quest" in p else (p["flag"], 1) for p in parts["all"]]
        for n in range(len(on) + 1):
            raw = build_synthetic_save([(q["flag"], step), *on[:n]], [])
            now = next(x for x in save_parser.parse_save_bytes(raw, items, None, quests)["quests"]["started"] if x["id"] == q["id"])
            assert sum(p["done"] for p in now["parts"]) == n, q["id"]
            assert [t.get("name") for t in now["at"]] == [p["name"] for p in parts["all"][n:]] or (n == len(on) and all("name" not in t for t in now["at"])), q["id"]

    # A mod's own quest name shows once the save has that mod.
    overlay = save_parser.load_mods(ROOT / "data" / "mods.json")
    flags = {m["id"]: m["flags"][0] for m in overlay["mods"]}
    renamed = [q for q in quests if "names" in q]
    assert renamed and all(set(q["names"]) <= set(flags) and q["name"] not in q["names"].values() for q in renamed)
    for q in renamed:
        for on, want in ((None, q["name"]), *q["names"].items()):
            raw = build_synthetic_save([(q["flag"], h("Complete"))] + ([(flags[on], 0)] if on else []), [])
            assert save_parser.parse_save_bytes(raw, items, overlay, quests)["quests"]["started"][0]["name"] == want

    assert save_parser._holds([["on", 5], "not", ["in", 6, [7, 8]], "and"], {6: 8})
    assert not save_parser._holds([["on", 5], "not", ["in", 6, [7, 8]], "and"], {5: 1, 6: 8})
    assert save_parser._holds([["on", 5], ["in", 6, [7]], "or"], {5: 1})
    print("Quest log tests passed.")


def test_voices_dataset() -> None:
    voices = json.loads((ROOT / "data" / "voices.json").read_text(encoding="utf-8"))
    assert len(voices) == 240, len(voices)
    assert [v["index"] for v in voices] == list(range(240))
    assert len({v["id"] for v in voices}) == 240
    counts: dict[tuple[str, str], int] = {}
    for v in voices:
        counts[(v["speaker"], v["layer"])] = counts.get((v["speaker"], v["layer"]), 0) + 1
        assert abs(v["x"]) <= 5000 and abs(v["z"]) <= 4000 and -2500 <= v["y"] <= 3500, v
        assert v["name"].strip() and v["place"].strip(), v
    assert counts == {("Rauru", "sky"): 35, ("Zelda", "surface"): 150, ("Master Kohga", "depths"): 55}, counts
    r2 = next(v for v in voices if v["id"] == "rauru_002")
    assert r2["z"] == 1650 and r2["y"] == 2403, r2
    print("Voice dataset tests passed.")


if __name__ == "__main__":
    test_parse_raw_and_zip()
    test_mod_overlay()
    test_quest_chests_and_stamps()
    test_moved_items()
    test_quest_log()
    test_voices_dataset()
