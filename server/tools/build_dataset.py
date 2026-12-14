#!/usr/bin/env python3
"""Build zelda-notes-local/data/items.json from open-source zeldamods datasets.

Sources (MIT / open-source):
- zeldamods/objmap-totk (static.json, korok_ids.json)
- zeldamods/radar-totk (map_pct.json, Dungeon.json, LocationMarker.json)
- radar-totk.zeldamods.org REST API (Bubbulfrogs, Addison, Sage's Wills, Old Maps, Yiga, Bosses)
"""
from __future__ import annotations

import json
import sys
import urllib.parse
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))

from save_parser import mmh3  # noqa: E402

OUT_PATH = ROOT / "data" / "items.json"

STATIC_URL = "https://objmap-totk.zeldamods.org/game_files/map_summary/MainField/static.json"
KOROK_IDS_URL = "https://raw.githubusercontent.com/zeldamods/objmap-totk/master/korok_ids.json"
MAP_PCT_URL = "https://raw.githubusercontent.com/zeldamods/radar-totk/master/map_pct.json"
DUNGEON_URL = "https://raw.githubusercontent.com/zeldamods/radar-totk/master/Dungeon.json"
LOC_NAMES_URL = "https://raw.githubusercontent.com/zeldamods/radar-totk/master/LocationMarker.json"
RADAR_BASE = "https://radar-totk.zeldamods.org"


def fetch_json(url: str) -> Any:
    req = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0"})
    with urllib.request.urlopen(req, timeout=30) as resp:
        return json.loads(resp.read().decode("utf-8"))


def radar_search(map_type: str, query: str, limit: int = 2000) -> list[dict[str, Any]]:
    q = urllib.parse.quote(query)
    return fetch_json(f"{RADAR_BASE}/objs/{map_type}/?q={q}&limit={limit}")


def layer_from_y(y: float, hint: str | None = None) -> str:
    if hint == "MinusField":
        return "depths"
    if hint and hint.startswith("Sky"):
        return "sky"
    if y >= 750.0:
        return "sky"
    if y < -50.0:
        return "depths"
    return "surface"


def pos_dict(x: float, y: float, z: float, layer: str | None = None, hint: str | None = None) -> dict[str, Any]:
    return {
        "x": round(float(x), 2),
        "y": round(float(y), 2),
        "z": round(float(z), 2),
        "layer": layer or layer_from_y(float(y), hint),
    }


def make_boss_name(actor: str) -> str:
    mapping = {
        "Enemy_Giant_Junior": "Hinox",
        "Enemy_Giant_Middle": "Blue Hinox",
        "Enemy_Giant_Senior": "Black Hinox",
        "Enemy_Giant_Bone": "Stalnox",
        "Enemy_Golem_Junior": "Stone Talus",
        "Enemy_Golem_Middle": "Stone Talus (Luminous)",
        "Enemy_Golem_Senior": "Stone Talus (Rare)",
        "Enemy_Golem_Fire": "Igneo Talus",
        "Enemy_Golem_Ice": "Frost Talus",
        "Enemy_Golem_Fort_A": "Battle Talus",
        "Enemy_Sandworm": "Molduga",
        "Enemy_Zonau_BlockMaster_Junior": "Flux Construct I",
        "Enemy_Zonau_BlockMaster_Middle": "Flux Construct II",
        "Enemy_Zonau_BlockMaster_Senior": "Flux Construct III",
        "Enemy_Mogurudo_Junior": "Frox",
        "Enemy_Mogurudo_Middle": "Obsidian Frox",
        "Enemy_Mogurudo_Senior": "Frox (Fierce)",
        "Enemy_Drake_Fire": "Flame Gleeok",
        "Enemy_Drake_Ice": "Frost Gleeok",
        "Enemy_Drake_Electric": "Thunder Gleeok",
        "Enemy_Drake_Mix": "King Gleeok",
    }
    return mapping.get(actor, actor.replace("Enemy_", "").replace("_", " "))


def build() -> list[dict[str, Any]]:
    print("Fetching static.json, map_pct.json, korok_ids.json, names...")
    static_markers = fetch_json(STATIC_URL)["markers"]
    map_pct = fetch_json(MAP_PCT_URL)
    korok_ids_raw = fetch_json(KOROK_IDS_URL)
    dungeon_names = fetch_json(DUNGEON_URL)
    loc_names = fetch_json(LOC_NAMES_URL)

    pct_names_by_name: dict[str, str] = {}
    for group in map_pct.values():
        for entry in group:
            if entry.get("name") and entry.get("ui_name"):
                pct_names_by_name[entry["name"]] = entry["ui_name"]

    korok_meta: dict[str, dict[str, Any]] = {}
    for k in korok_ids_raw:
        korok_meta[str(k["hash_id"])] = k

    items: list[dict[str, Any]] = []
    idx_counter = 0

    def add_item(
        cat: str,
        name: str,
        pos: dict[str, Any],
        *,
        rule: str = "nonzero",
        h: int | None = None,
        hashes: list[int] | None = None,
        guid: str | None = None,
        region: str | None = None,
        seeds: int | None = None,
        internal: str | None = None,
    ) -> None:
        nonlocal idx_counter
        idx_counter += 1
        rec: dict[str, Any] = {
            "id": f"{cat}_{idx_counter}",
            "cat": cat,
            "name": name,
            "x": pos["x"],
            "y": pos["y"],
            "z": pos["z"],
            "layer": pos["layer"],
            "rule": rule,
        }
        if h is not None:
            rec["hash"] = h
        if hashes is not None:
            rec["hashes"] = hashes
        if guid is not None:
            rec["guid"] = guid
        if region:
            rec["region"] = region
        if seeds is not None:
            rec["seeds"] = seeds
        if internal:
            rec["internal"] = internal
        items.append(rec)

    # 1. Shrines (152)
    for s in static_markers["Dungeon"]:
        mid = s["MessageID"]
        t = s["Translate"]
        display = dungeon_names.get(mid) or pct_names_by_name.get(mid) or mid
        add_item(
            "shrine",
            display,
            pos_dict(t["X"], t["Y"], t["Z"]),
            rule="clear",
            h=mmh3(f"DungeonState.{mid}"),
            internal=mid,
        )

    # 2. Lightroots (120)
    for lr in static_markers["CheckPoint"]:
        mid = lr["MessageID"]
        t = lr["Translate"]
        display = pct_names_by_name.get(mid) or dungeon_names.get(mid) or loc_names.get(mid) or mid
        add_item(
            "lightroot",
            display,
            pos_dict(t["X"], t["Y"], t["Z"], layer="depths"),
            rule="open",
            h=mmh3(f"ArrivalPointState.{mid}"),
            internal=mid,
        )

    # 3. Skyview Towers (15)
    for tw in map_pct["Towers"]:
        t = tw["Trans"][0]
        add_item(
            "skyview_tower",
            tw.get("ui_name") or tw["name"],
            pos_dict(t[0], t[1], t[2], layer="surface"),
            rule="nonzero",
            h=mmh3(f"IsOpenCannon.{tw['name']}"),
            internal=tw["name"],
        )

    # 4. Koroks (800 hidden + 100 carry = 1000 seeds)
    for k in map_pct["Koroks"]:
        t = k["Trans"][0]
        flag = k["flag"]
        iid = k["InstanceID"][0]
        meta = korok_meta.get(iid, {})
        kid = meta.get("id")
        if flag.startswith("KorokCarryProgress."):
            label = f"Korok Friends ({kid})" if kid else "Korok Friends"
            add_item(
                "carry_korok",
                label,
                pos_dict(t[0], t[1], t[2]),
                rule="clear",
                h=mmh3(flag),
                seeds=2,
                internal=kid or iid,
            )
        else:
            label = f"Korok Seed {kid}" if kid else "Korok Seed"
            add_item(
                "hidden_korok",
                label,
                pos_dict(t[0], t[1], t[2]),
                rule="nonzero",
                h=mmh3(flag),
                seeds=1,
                internal=kid or iid,
            )

    # 5. Caves & Wells (from static.json)
    for c in static_markers["Cave"]:
        mid = c["MessageID"]
        t = c["Translate"]
        is_well = mid.startswith("Well_")
        display = loc_names.get(mid) or pct_names_by_name.get(mid) or mid
        add_item(
            "well" if is_well else "cave",
            display,
            pos_dict(t["X"], t["Y"], t["Z"]),
            rule="nonzero",
            h=mmh3(f"IsVisitLocation.{mid}"),
            internal=mid,
        )

    # 6. Chasms (36)
    for ch in static_markers["Chasm"]:
        mid = ch["MessageID"]
        t = ch["Translate"]
        display = loc_names.get(mid) or pct_names_by_name.get(mid) or mid
        add_item(
            "chasm",
            display,
            pos_dict(t["X"], t["Y"], t["Z"], layer="surface"),
            rule="nonzero",
            h=mmh3(f"IsVisitLocation.{mid}"),
            internal=mid,
        )

    # 7. Dragon's Tears (12)
    tear_names = {
        "DragonTears01": "Dragon's Tear #01 — Where Am I?",
        "DragonTears02": "Dragon's Tear #02 — An Unfamiliar World",
        "DragonTears03": "Dragon's Tear #03 — Mineru's Counsel",
        "DragonTears04": "Dragon's Tear #04 — The Gerudo Assault",
        "DragonTears05": "Dragon's Tear #05 — A Show of Fealty",
        "DragonTears06": "Dragon's Tear #06 — Zelda and Sonia",
        "DragonTears07": "Dragon's Tear #07 — Sonia Is Caught by Treachery",
        "DragonTears08": "Dragon's Tear #08 — Birth of the Demon King",
        "DragonTears09": "Dragon's Tear #09 — The Sages' Vow",
        "DragonTears10": "Dragon's Tear #10 — A King's Duty",
        "DragonTears11": "Dragon's Tear #11 — A Master Sword Through Time",
        "DragonTears12": "Dragon's Tear #12 — Tears of the Dragon",
    }
    for dt in static_markers["DragonTears"]:
        mid = dt["MessageID"]
        t = dt["Translate"]
        add_item(
            "dragon_tear",
            tear_names.get(mid, mid),
            pos_dict(t["X"], t["Y"], t["Z"], layer="surface"),
            rule="nonzero",
            h=mmh3(f"Complete_{mid}"),
            internal=mid,
        )

    # 8. Fairy Fountains (5)
    for ff in map_pct["Fairy Fountains"]:
        t = ff["Trans"][0]
        add_item(
            "great_fairy",
            ff.get("ui_name") or ff["name"],
            pos_dict(t[0], t[1], t[2], layer="surface"),
            rule="nonzero",
            h=mmh3(ff["flag"]),
            internal=ff["name"],
        )

    # 9. Named Locations (deduplicated IsVisitLocation.* + Labs + Places of Interest + Large Dungeons + Dispensers)
    seen_loc_flags: set[str] = set()
    loc_sources = (
        [x for x in map_pct["Spots"] if x["flag"].startswith("IsVisitLocation.")]
        + map_pct["Places of Interest"]
        + map_pct["Labs"]
        + map_pct["Large Dungeons"]
        + map_pct["Recycle Boxes"]
    )
    for loc in loc_sources:
        flag = loc["flag"]
        if flag in seen_loc_flags:
            continue
        seen_loc_flags.add(flag)
        raw_t = loc["Trans"][0]
        t = raw_t["Trans"] if isinstance(raw_t, dict) else raw_t
        parts = [p.strip() for p in flag.split("&&")]
        if len(parts) == 1:
            add_item(
                "location",
                loc.get("ui_name") or loc["name"],
                pos_dict(t[0], t[1], t[2]),
                rule="nonzero",
                h=mmh3(parts[0]),
                internal=loc["name"],
            )
        else:
            add_item(
                "location",
                loc.get("ui_name") or loc["name"],
                pos_dict(t[0], t[1], t[2]),
                rule="all_nonzero",
                hashes=[mmh3(p) for p in parts],
                internal=loc["name"],
            )

    # 10. Bubbulfrogs (147) — fetch LocationName from obj/<objid>
    print("Fetching Bubbulfrog cave bindings from radar-totk...")
    frogs = radar_search("MainField", "Bubbulfrog")

    def fetch_frog(obj: dict[str, Any]) -> tuple[dict[str, Any], str]:
        detail = fetch_json(f"{RADAR_BASE}/obj/{obj['objid']}")
        loc_name = (detail.get("data") or {}).get("Dynamic", {}).get("LocationName", "")
        return obj, loc_name

    with ThreadPoolExecutor(max_workers=16) as pool:
        for obj, loc_name in pool.map(fetch_frog, frogs):
            if not loc_name:
                continue
            p = obj["pos"]
            cave_title = loc_names.get(loc_name) or pct_names_by_name.get(loc_name) or loc_name
            add_item(
                "bubbul",
                f"Bubbulfrog — {cave_title}",
                pos_dict(p[0], p[1], p[2], hint=obj.get("fieldarea")),
                rule="nonzero",
                h=mmh3(f"IsGetCaveMasterMedal.{loc_name}"),
                region=obj.get("region"),
                internal=loc_name,
            )

    # 11. Addison Signs (81)
    print("Fetching Addison Signs, Sage's Wills, Old Maps, Yiga Schematics, Bosses...")
    for idx, ad in enumerate(radar_search("MainField", "Addison NOT Complete"), 1):
        p = ad["pos"]
        reg = ad.get("region") or "Hyrule"
        add_item(
            "addison_sign",
            f"Addison Sign ({reg} #{idx})",
            pos_dict(p[0], p[1], p[2], hint=ad.get("fieldarea")),
            rule="guid",
            guid=str(int(ad["hash_id"], 16)),
            region=ad.get("region"),
        )

    # 12. Sage's Wills (20)
    for idx, sw in enumerate(radar_search("MainField", "Obj_SageWill"), 1):
        p = sw["pos"]
        add_item(
            "sages_will",
            f"Sage's Will #{idx:02d}",
            pos_dict(p[0], p[1], p[2], hint=sw.get("fieldarea")),
            rule="guid",
            guid=str(int(sw["hash_id"], 16)),
            region=sw.get("region"),
        )

    # 13. Old Maps (31)
    for om in radar_search("MainField", "Obj_TreasureMap"):
        p = om["pos"]
        drop_val = (om.get("drop") or {}).get("value") or ["Old Map"]
        code = drop_val[0].split("_")[-1] if drop_val else "??"
        add_item(
            "old_map",
            f"Old Map ({code})",
            pos_dict(p[0], p[1], p[2], hint=om.get("fieldarea")),
            rule="guid",
            guid=str(int(om["hash_id"], 16)),
            region=om.get("region"),
        )

    # 14. Yiga Schematics (34)
    for ys in radar_search("MinusField", "AutoBuilderDraftAssassin"):
        p = ys["pos"]
        drop_val = (ys.get("drop") or {}).get("value") or []
        if not drop_val:
            continue
        draft_actor = drop_val[0]
        num = draft_actor.split("_")[-1]
        add_item(
            "yiga_schematic",
            f"Yiga Schematic #{num}",
            pos_dict(p[0], p[1], p[2], layer="depths"),
            rule="nonzero",
            h=mmh3(f"ReadyMadeAutoBuilderDraft.{draft_actor}.IsOwned"),
            internal=draft_actor,
        )

    # 15. Schema Stones (12) — at Forge/Smelt constructs & Temple sites
    schema_coords = [
        ("Obj_AutoBuilderDraft_00", "Schema Stone: Beam Cycle", -779.0, -497.0, -424.0),
        ("Obj_AutoBuilderDraft_01", "Schema Stone: Balloon", -3640.0, -586.0, -1816.0),
        ("Obj_AutoBuilderDraft_02", "Schema Stone: Rocket Platform", 1590.0, -497.0, 2750.0),
        ("Obj_AutoBuilderDraft_03", "Schema Stone: Instant Kitchen", 2150.0, -640.0, -2420.0),
        ("Obj_AutoBuilderDraft_04", "Schema Stone: Bolt Boat", 3610.0, -495.0, 2110.0),
        ("Obj_AutoBuilderDraft_05", "Schema Stone: Bridge", -3895.0, -475.0, 2905.0),
        ("Obj_AutoBuilderDraft_06", "Schema Stone: Bomb Bouquet", 3360.0, -560.0, -3270.0),
        ("Obj_AutoBuilderDraft_07", "Schema Stone: Shock Emitter", -3620.0, -485.0, -1040.0),
        ("Obj_AutoBuilderDraft_08", "Schema Stone: Dirigible", 355.0, -480.0, 3440.0),
        ("Obj_AutoBuilderDraft_09", "Schema Stone: Automated Ally", 1680.0, -830.0, -2430.0),
        ("Obj_AutoBuilderDraft_10", "Schema Stone: Fanplane", -815.0, -460.0, 1935.0),
        ("Obj_AutoBuilderDraft_11", "Schema Stone: Hot-Air Balloon", -810.0, -460.0, 1945.0),
    ]
    for draft_actor, title, sx, sy, sz in schema_coords:
        add_item(
            "schema_stone",
            title,
            pos_dict(sx, sy, sz, layer="depths"),
            rule="nonzero",
            h=mmh3(f"ReadyMadeAutoBuilderDraft.{draft_actor}.IsOwned"),
            internal=draft_actor,
        )

    # 16. Overworld Bosses (Monster Medals)
    boss_queries = [
        ("hinox", "MainField", "Enemy_Giant"),
        ("hinox", "MinusField", "Enemy_Giant"),
        ("talus", "MainField", "Enemy_Golem NOT Little"),
        ("talus", "MinusField", "Enemy_Golem NOT Little"),
        ("molduga", "MainField", "Molduga"),
        ("flux_construct", "MainField", '"Flux Construct"'),
        ("flux_construct", "MinusField", '"Flux Construct"'),
        ("frox", "MinusField", "Frox NOT Baby"),
        ("gleeok", "MainField", "Enemy_Drake"),
        ("gleeok", "MinusField", "Enemy_Drake"),
    ]
    seen_boss_hashes: set[int] = set()
    for cat, map_type, query in boss_queries:
        for b in radar_search(map_type, query):
            iid = int(b["hash_id"], 16)
            if iid in seen_boss_hashes:
                continue
            seen_boss_hashes.add(iid)
            p = b["pos"]
            add_item(
                cat,
                make_boss_name(b["name"]),
                pos_dict(p[0], p[1], p[2], hint="MinusField" if map_type == "MinusField" else b.get("fieldarea")),
                rule="nonzero",
                h=mmh3(f"IsDefeatBossEnemy.{iid}"),
                region=b.get("region"),
                internal=str(iid),
            )

    OUT_PATH.parent.mkdir(parents=True, exist_ok=True)
    OUT_PATH.write_text(json.dumps(items, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")

    from collections import Counter
    counts = Counter(x["cat"] for x in items)
    print(f"Wrote {len(items)} items to {OUT_PATH}:")
    for cat, cnt in sorted(counts.items()):
        print(f"  {cat:16s}: {cnt}")
    return items


if __name__ == "__main__":
    build()
