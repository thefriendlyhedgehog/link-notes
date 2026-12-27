"""Tears of the Kingdom progress.sav parser and 100% completion calculator.

Parses raw `progress.sav` binaries as well as JKSV `.zip` backups containing
`progress.sav`. Uses the (u32 hash, u32 value) table starting at offset 0x28
up to MetaData.SaveTypeHash (0xA3DB7114), followed by the null-terminated u64
GUID array.
"""
from __future__ import annotations

import io
import json
import re
import struct
import zipfile
from pathlib import Path
from typing import Any

HEADER_MAGIC = 0x01020304
TABLE_START = 0x28
SAVE_TYPE_HASH = 0xA3DB7114  # MetaData.SaveTypeHash
PLAYTIME_HASH = 0xE573F564

STATUS_CLEAR = 1654019904  # mmh3('Clear')
STATUS_OPEN = 404286466    # mmh3('Open')
STATUS_ENTER = 2121473774  # mmh3('Enter')

CATEGORY_ORDER = [
    "shrine",
    "lightroot",
    "hidden_korok",
    "carry_korok",
    "bubbul",
    "cave",
    "well",
    "chasm",
    "skyview_tower",
    "location",
    "sages_will",
    "old_map",
    "addison_sign",
    "dragon_tear",
    "great_fairy",
    "schema_stone",
    "yiga_schematic",
    "hinox",
    "talus",
    "molduga",
    "flux_construct",
    "frox",
    "gleeok",
]

CATEGORY_LABELS = {
    "shrine": "Shrines",
    "lightroot": "Lightroots",
    "hidden_korok": "Koroks (Hidden)",
    "carry_korok": "Korok Friends",
    "bubbul": "Bubbulfrogs",
    "cave": "Caves",
    "well": "Wells",
    "chasm": "Chasms",
    "skyview_tower": "Skyview Towers",
    "location": "Named Locations",
    "sages_will": "Sage's Wills",
    "old_map": "Old Maps",
    "addison_sign": "Addison Signs",
    "dragon_tear": "Dragon's Tears",
    "great_fairy": "Fairy Fountains",
    "schema_stone": "Schema Stones",
    "yiga_schematic": "Yiga Schematics",
    "hinox": "Hinox & Stalnox",
    "talus": "Stone Talus",
    "molduga": "Molduga",
    "flux_construct": "Flux Construct",
    "frox": "Frox",
    "gleeok": "Gleeok",
}


class SaveError(Exception):
    """Raised when a buffer is not a valid TotK progress.sav or JKSV zip."""


def mmh3(text: str, seed: int = 0) -> int:
    """Compute MurmurHash3 x86 32-bit hash matching TotK's GameData table."""
    key = text.encode("utf-8")
    h = seed & 0xFFFFFFFF
    c1, c2 = 0xCC9E2D51, 0x1B873593
    n = len(key) // 4
    for i in range(n):
        k = struct.unpack_from("<I", key, i * 4)[0]
        k = (k * c1) & 0xFFFFFFFF
        k = ((k << 15) | (k >> 17)) & 0xFFFFFFFF
        k = (k * c2) & 0xFFFFFFFF
        h ^= k
        h = ((h << 13) | (h >> 19)) & 0xFFFFFFFF
        h = (h * 5 + 0xE6546B64) & 0xFFFFFFFF

    tail = key[n * 4 :]
    k = 0
    if len(tail) >= 3:
        k ^= tail[2] << 16
    if len(tail) >= 2:
        k ^= tail[1] << 8
    if tail:
        k ^= tail[0]
        k = (k * c1) & 0xFFFFFFFF
        k = ((k << 15) | (k >> 17)) & 0xFFFFFFFF
        k = (k * c2) & 0xFFFFFFFF
        h ^= k

    h ^= len(key)
    h ^= h >> 16
    h = (h * 0x85EBCA6B) & 0xFFFFFFFF
    h ^= h >> 13
    h = (h * 0xC2B2AE35) & 0xFFFFFFFF
    h ^= h >> 16
    return h


SAVE_POS_HASH = mmh3("PlayerStatus.SavePos")
HEART_MAX_HASH = mmh3("PlayerStatus.HeartMax")
STAMINA_MAX_HASH = mmh3("PlayerStatus.StaminaMax")
RUPEE_HASH = mmh3("Pouch.Rupee")
KOROK_SEED_STOCK_HASH = mmh3("Pouch.KorokNuts")


def read_table(buf: bytes) -> tuple[dict[int, int], int]:
    """Return ({hash: value}, guid_array_offset) from a progress.sav buffer."""
    if len(buf) < TABLE_START + 8 or struct.unpack_from("<I", buf, 0)[0] != HEADER_MAGIC:
        raise SaveError("Not a valid TotK progress.sav (invalid header magic)")

    table: dict[int, int] = {}
    guid_offset: int | None = None
    end = len(buf) - 8
    for off in range(TABLE_START, end + 1, 8):
        h, v = struct.unpack_from("<II", buf, off)
        if h == SAVE_TYPE_HASH:
            guid_offset = v
            break
        table.setdefault(h, v)

    if guid_offset is None:
        raise SaveError("Hash table terminator (SaveTypeHash) not found")
    return table, guid_offset


def read_guids(buf: bytes, offset: int) -> set[int]:
    """Return the set of u64 GUIDs starting at `offset` until 0; a save cut off before that is refused."""
    guids: set[int] = set()
    if offset == 0:
        return guids
    for off in range(offset, len(buf) - 7, 8):
        g = struct.unpack_from("<Q", buf, off)[0]
        if g == 0:
            return guids
        guids.add(g)
    raise SaveError("This save file is incomplete")


def layer_at(y: float) -> str:
    """Surface places go from -105 to 749 m; the Depths start at -132 m (same limits as the bridge)."""
    return "sky" if y >= 750 else ("depths" if y < -118 else "surface")


def player_position(buf: bytes, table: dict[int, int]) -> dict[str, Any] | None:
    """Extract PlayerStatus.SavePos Vector3 if present and valid."""
    off = table.get(SAVE_POS_HASH)
    if off is None or not 0 < off <= len(buf) - 12:
        return None
    x, y, z = struct.unpack_from("<3f", buf, off)
    if not all(abs(v) < 20000 for v in (x, y, z)) or (x, y, z) == (0.0, 0.0, 0.0):
        return None
    return {"x": round(x, 1), "y": round(y, 1), "z": round(z, 1), "layer": layer_at(y)}


# Stamps the player put on the in-game map: parallel arrays of icon, position and layer.
STAMP_TYPE_HASH = 0x14D7F4C4
STAMP_POS_HASH = 0xF24FC2E7
STAMP_LAYER_HASH = 0xD2025694
STAMP_ICONS = {
    0xB3005873: "sword", 0x9F0D8121: "pot", 0x0A8749F6: "face", 0x57BD0C79: "diamond", 0xC6AA2E79: "heart",
    0x55511229: "star", 0x0AEDDE59: "chest", 0x3028107D: "skull", 0x51B0BED0: "leaf", 0x8093120E: "crystal",
}
STAMP_LAYERS = {0xB1085C38: "sky", 0x24950135: "surface", 0xF0235D8D: "depths"}


def map_stamps(buf: bytes, table: dict[int, int]) -> list[dict[str, Any]]:
    """Stamps on the in-game map, in the order they were placed."""
    offs = [table.get(h, 0) for h in (STAMP_TYPE_HASH, STAMP_POS_HASH, STAMP_LAYER_HASH)]
    if not all(0 < o <= len(buf) - 4 for o in offs):
        return []
    types, pos, layers = offs
    count = min(struct.unpack_from("<I", buf, o)[0] for o in offs)
    if count > 1000 or types + 4 + count * 4 > len(buf) or pos + 4 + count * 8 > len(buf) or layers + 4 + count * 4 > len(buf):
        return []
    out: list[dict[str, Any]] = []
    for i in range(count):
        icon = STAMP_ICONS.get(struct.unpack_from("<I", buf, types + 4 + i * 4)[0])
        layer = STAMP_LAYERS.get(struct.unpack_from("<I", buf, layers + 4 + i * 4)[0])
        x, z = struct.unpack_from("<2f", buf, pos + 4 + i * 8)
        if icon and layer and abs(x) < 20000 and abs(z) < 20000:
            out.append({"icon": icon, "x": round(x, 1), "z": round(z, 1), "layer": layer})
    return out


def extract_progress_sav(raw_bytes: bytes) -> tuple[bytes, str]:
    """Accept raw `progress.sav` bytes or a JKSV `.zip` containing `progress.sav`."""
    if len(raw_bytes) >= 4 and struct.unpack_from("<I", raw_bytes, 0)[0] == HEADER_MAGIC:
        return raw_bytes, "progress.sav"

    if raw_bytes[:2] == b"PK":
        try:
            with zipfile.ZipFile(io.BytesIO(raw_bytes), "r") as zf:
                candidates = [
                    info for info in zf.infolist()
                    if not info.is_dir() and info.filename.lower().endswith("progress.sav")
                ]
                if not candidates:
                    raise SaveError("ZIP archive does not contain progress.sav")

                def sort_key(info: zipfile.ZipInfo) -> tuple[int, int, tuple[int, ...]]:
                    name = info.filename.replace("\\", "/")
                    m = re.search(r"slot_(\d+)/progress\.sav$", name, re.I)
                    slot_score = 1 if m and m.group(1) == "00" else (0 if m else -1)
                    return (slot_score, info.file_size, info.date_time)

                best = max(candidates, key=sort_key)
                return zf.read(best.filename), best.filename
        except zipfile.BadZipFile as exc:
            raise SaveError(f"Corrupt ZIP archive: {exc}") from exc

    raise SaveError("Unsupported file format: expected progress.sav or JKSV .zip")


def _eval_item(item: dict[str, Any], table: dict[int, int], guids: set[int]) -> tuple[bool, bool]:
    """Return (done, discovered) for a single item record."""
    rule = item.get("rule", "nonzero")
    if rule == "guid":
        g = int(item["guid"])
        done = g in guids
        if not done and item.get("fallback_hash") is not None:
            done = bool(table.get(int(item["fallback_hash"]), 0))
        return done, False

    if rule == "all_nonzero":
        hashes = item.get("hashes") or []
        done = bool(hashes) and all(bool(table.get(int(h), 0)) for h in hashes)
        return done, False

    h = int(item["hash"])
    status = table.get(h)
    if status is None:
        return False, False
    if rule == "clear":
        return status == STATUS_CLEAR, status in (STATUS_OPEN, STATUS_ENTER)
    if rule == "open":
        return status == STATUS_OPEN, False
    return status != 0, False


def _medal_tier(pct: float) -> str:
    if pct >= 100.0:
        return "master"
    if pct >= 75.0:
        return "gold"
    if pct >= 40.0:
        return "silver"
    if pct > 0.0:
        return "bronze"
    return "none"


def build_medals(categories: dict[str, dict[str, Any]], stats: dict[str, Any]) -> list[dict[str, Any]]:
    """Build Zelda Notes–style milestone medals from category counts."""
    specs = [
        ("shrine", "Shrine Conqueror", "Clear all 152 Shrines of Light"),
        ("lightroot", "Master of the Depths", "Activate all 120 Lightroots"),
        ("korok_seeds", "Korok Benefactor", "Collect all 1,000 Korok Seeds"),
        ("bubbul", "Koltin's Patron", "Claim all 147 Bubbul Gems"),
        ("cave", "Spelunker of Hyrule", "Discover all Cave Entrances"),
        ("well", "Well Explorer", "Visit all 59 Wells"),
        ("addison_sign", "President's Supporter", "Help Addison with all 81 Signs"),
        ("sages_will", "Wisdom of the Sages", "Collect all 20 Sage's Wills"),
        ("old_map", "Treasure Seeker", "Find all 31 Old Maps"),
        ("skyview_tower", "Skywatcher", "Activate all 15 Skyview Towers"),
        ("dragon_tear", "Keeper of Memories", "Witness all 12 Dragon's Tears"),
        ("monster_medals", "Monster Hunter", "Defeat Overworld Bosses"),
    ]
    medals = []
    for key, title, desc in specs:
        if key == "korok_seeds":
            cur = stats["korok_seeds"]
            tot = stats["korok_seeds_total"]
        elif key == "monster_medals":
            boss_keys = ("hinox", "talus", "molduga", "flux_construct", "frox", "gleeok")
            cur = sum(categories.get(k, {}).get("done", 0) for k in boss_keys)
            tot = sum(categories.get(k, {}).get("total", 0) for k in boss_keys)
        else:
            c = categories.get(key, {"done": 0, "total": 0})
            cur, tot = c["done"], c["total"]

        pct = round((cur / tot * 100.0) if tot else 0.0, 1)
        medals.append({
            "id": key,
            "title": title,
            "description": desc,
            "done": cur,
            "total": tot,
            "percent": pct,
            "tier": _medal_tier(pct),
        })
    return medals


def load_mods(path: Path | str) -> dict[str, Any]:
    """Load the optional mod overlay ({"mods": [...], "items": [...], "moved": [...]}); empty if absent."""
    p = Path(path)
    if not p.is_file():
        return {"mods": [], "items": [], "moved": []}
    data = json.loads(p.read_text(encoding="utf-8"))
    return {"mods": data.get("mods", []), "items": data.get("items", []), "moved": data.get("moved", [])}


def evaluate_mods(
    overlay: dict[str, Any] | None, table: dict[int, int], guids: set[int]
) -> tuple[list[dict[str, Any]], list[str]]:
    """Return (per-mod status, opened mod chest ids).

    A mod counts as installed when the save holds one of the flags only that mod
    registers, or when a chest that only exists with that mod has been opened.
    Kept apart from the base-game categories so stock completion never changes.
    """
    status: dict[str, dict[str, Any]] = {}
    for m in (overlay or {}).get("mods", []):
        status[m["id"]] = {
            "id": m["id"],
            "name": m["name"],
            "detected": any(int(h) in table for h in m.get("flags", [])),
            "done": 0,
            "total": 0,
        }
    done_ids: list[str] = []
    for item in (overlay or {}).get("items", []):
        st = status[item["mod"]]
        st["total"] += 1
        if _eval_item(item, table, guids)[0]:
            st["done"] += 1
            done_ids.append(item["id"])
            if item.get("added"):
                st["detected"] = True
    return list(status.values()), done_ids


def move_items(
    items: list[dict[str, Any]], overlay: dict[str, Any] | None, mods: list[dict[str, Any]]
) -> list[dict[str, Any]]:
    """Base-game items an installed mod put somewhere else (other chest, other place)."""
    on = {m["id"] for m in mods if m["detected"]}
    moved = {m["id"]: m for m in (overlay or {}).get("moved", []) if m["mod"] in on}
    return [{**it, **moved[it["id"]]} if it["id"] in moved else it for it in items] if moved else items


def later_chests(overlay: dict[str, Any] | None, table: dict[int, int], done: list[str]) -> list[str]:
    """Mod chests that a quest has yet to make appear."""
    opened = set(done)
    return [
        it["id"] for it in (overlay or {}).get("items", [])
        if it.get("need") and it["id"] not in opened and table.get(it["need"]["flag"]) not in it["need"]["values"]
    ]


QUEST_NOT_READY, QUEST_READY = mmh3("NotReady"), mmh3("Ready")
QUEST_COMPLETE = mmh3("Complete")


def _holds(rule: list[Any], table: dict[int, int]) -> bool:
    """A condition from quests.json, in postfix order: a flag is on, a flag has one of some values, not, and, or."""
    stack: list[bool] = []
    for op in rule:
        if op == "not":
            stack.append(not stack.pop())
        elif op in ("and", "or"):
            b, a = stack.pop(), stack.pop()
            stack.append(a and b if op == "and" else a or b)
        elif op[0] == "on":
            stack.append(bool(table.get(op[1], 0)))
        else:
            stack.append(table.get(op[1]) in op[2])
    return stack.pop()


def quest_log(
    quests: list[dict[str, Any]], table: dict[int, int], mods: list[dict[str, Any]]
) -> dict[str, Any]:
    """Quests that were started, with the places their current step leads to, the ones that can be started,
    and how many this game has.

    A quest that an installed mod renamed has that name here, as in the game."""
    on = [m["id"] for m in mods if m["detected"]]
    flag_of = {q["id"]: q["flag"] for q in quests}
    total = 0
    started: list[dict[str, Any]] = []
    ready: list[dict[str, Any]] = []
    for q in quests:
        now = table.get(q["flag"])
        if now is None:  # a mod's quest, and this save does not have the mod
            continue
        total += 1
        if now == QUEST_NOT_READY:
            continue
        entry = {k: q[k] for k in ("id", "name", "kind", "mod") if k in q}
        entry["name"] = next((q["names"][m] for m in on if m in q.get("names", {})), q["name"])
        entry["flag"] = q["flag"]
        if now == QUEST_READY:  # everything it waits for has happened: it can be started
            ready.append({**entry, "done": False, "start": True, "now": now, "who": q["start"].get("who", ""), "at": q["start"]["at"]})
            continue
        entry["done"] = now == QUEST_COMPLETE
        entry["now"] = now  # with the flag, what the overlay calls this step
        entry["of"] = len(q["order"])
        # Which step it is on, from 1; 0 for one this list does not have.
        entry["step"] = entry["of"] if entry["done"] else q["order"].index(now) + 1 if now in q["order"] else 0
        entry["at"] = [] if entry["done"] else [
            {k: t[k] for k in ("x", "y", "z", "layer", "name", "when") if k in t}
            for t in q["steps"].get(str(now), []) if not ("off" in t and _holds(t["off"], table))
        ]
        # Something to do one by one, in any order: what is left is where the quest leads.
        parts = q.get("parts")
        if parts and not entry["done"] and parts["first"] <= entry["step"] <= parts["last"]:
            def is_done(p: dict[str, Any]) -> bool:
                return table.get(flag_of[p["quest"]]) == QUEST_COMPLETE if "quest" in p else bool(table.get(p["flag"]))

            entry["parts"] = [{"name": p["name"], "done": is_done(p)} for p in parts["all"]]
            left = [p for p in parts["all"] if not is_done(p)]
            if left:
                entry["at"] = [{k: p[k] for k in ("x", "y", "z", "layer", "name", "when", "quest") if k in p} for p in left]
        started.append(entry)
    return {"total": total, "started": started, "ready": ready}


def parse_save_bytes(
    raw_bytes: bytes, items: list[dict[str, Any]], overlay: dict[str, Any] | None = None,
    quests: list[dict[str, Any]] | None = None,
) -> dict[str, Any]:
    """Parse raw `progress.sav` or JKSV `.zip` and evaluate completion against `items`."""
    buf, source_entry = extract_progress_sav(raw_bytes)
    table, guid_offset = read_table(buf)
    guids = read_guids(buf, guid_offset)

    done_ids: list[str] = []
    discovered_ids: list[str] = []
    categories: dict[str, dict[str, int]] = {}

    korok_seeds = 0
    korok_seeds_total = 0

    mods, mod_done_ids = evaluate_mods(overlay, table, guids)

    for item in move_items(items, overlay, mods):
        cat = item["cat"]
        bucket = categories.setdefault(cat, {"done": 0, "discovered": 0, "total": 0})
        bucket["total"] += 1

        weight = int(item.get("seeds", 1 if cat == "hidden_korok" else (2 if cat == "carry_korok" else 0)))
        if weight:
            korok_seeds_total += weight

        is_done, is_disc = _eval_item(item, table, guids)
        if is_done:
            bucket["done"] += 1
            done_ids.append(item["id"])
            if weight:
                korok_seeds += weight
        elif is_disc:
            bucket["discovered"] += 1
            discovered_ids.append(item["id"])

    # Compute official-style map completion percentage (100% map objects)
    map_cats = (
        "shrine", "lightroot", "hidden_korok", "carry_korok",
        "cave", "well", "chasm", "skyview_tower", "location", "dragon_tear", "great_fairy"
    )
    map_done = sum(categories.get(c, {}).get("done", 0) for c in map_cats)
    map_total = sum(categories.get(c, {}).get("total", 0) for c in map_cats)
    all_done = sum(b["done"] for b in categories.values())
    all_total = sum(b["total"] for b in categories.values())

    version_id = struct.unpack_from("<I", buf, 4)[0]
    playtime = int(table.get(PLAYTIME_HASH, 0))
    rupees = int(table.get(RUPEE_HASH, 0))

    stats = {
        "version_id": version_id,
        "playtime_sec": playtime,
        "rupees": rupees,
        "korok_seeds": korok_seeds,
        "korok_seeds_total": korok_seeds_total,
        "map_done": map_done,
        "map_total": map_total,
        "map_percent": round((map_done / map_total * 100.0) if map_total else 0.0, 2),
        "all_done": all_done,
        "all_total": all_total,
        "all_percent": round((all_done / all_total * 100.0) if all_total else 0.0, 2),
    }

    ordered_categories = {}
    for cat in CATEGORY_ORDER:
        if cat in categories:
            b = categories[cat]
            ordered_categories[cat] = {
                "label": CATEGORY_LABELS.get(cat, cat),
                "done": b["done"],
                "discovered": b["discovered"],
                "total": b["total"],
                "percent": round((b["done"] / b["total"] * 100.0) if b["total"] else 0.0, 1),
            }

    return {
        "loaded": True,
        "source_entry": source_entry,
        "player": player_position(buf, table),
        "stats": stats,
        "categories": ordered_categories,
        "medals": build_medals(categories, stats),
        "mods": mods,
        "done_ids": done_ids + mod_done_ids,
        "later_ids": later_chests(overlay, table, mod_done_ids),
        "stamps": map_stamps(buf, table),
        "quests": quest_log(quests or [], table, mods),
        "discovered_ids": discovered_ids,
    }


def empty_summary(items: list[dict[str, Any]], overlay: dict[str, Any] | None = None) -> dict[str, Any]:
    """Return a clean zeroed state when no save has been loaded yet."""
    categories: dict[str, dict[str, int]] = {}
    korok_seeds_total = 0
    for item in items:
        cat = item["cat"]
        bucket = categories.setdefault(cat, {"done": 0, "discovered": 0, "total": 0})
        bucket["total"] += 1
        if cat == "hidden_korok":
            korok_seeds_total += 1
        elif cat == "carry_korok":
            korok_seeds_total += 2

    map_cats = (
        "shrine", "lightroot", "hidden_korok", "carry_korok",
        "cave", "well", "chasm", "skyview_tower", "location", "dragon_tear", "great_fairy"
    )
    map_total = sum(categories.get(c, {}).get("total", 0) for c in map_cats)
    all_total = sum(b["total"] for b in categories.values())

    stats = {
        "version_id": 0,
        "playtime_sec": 0,
        "rupees": 0,
        "korok_seeds": 0,
        "korok_seeds_total": korok_seeds_total,
        "map_done": 0,
        "map_total": map_total,
        "map_percent": 0.0,
        "all_done": 0,
        "all_total": all_total,
        "all_percent": 0.0,
    }

    ordered_categories = {}
    for cat in CATEGORY_ORDER:
        if cat in categories:
            b = categories[cat]
            ordered_categories[cat] = {
                "label": CATEGORY_LABELS.get(cat, cat),
                "done": 0,
                "discovered": 0,
                "total": b["total"],
                "percent": 0.0,
            }

    return {
        "loaded": False,
        "source_entry": None,
        "player": None,
        "stats": stats,
        "categories": ordered_categories,
        "medals": build_medals(categories, stats),
        "mods": evaluate_mods(overlay, {}, set())[0],
        "done_ids": [],
        "quests": {"total": 0, "started": []},
        "discovered_ids": [],
    }


def load_quests(path: Path | str) -> list[dict[str, Any]]:
    """The quest list; empty if absent."""
    p = Path(path)
    return json.loads(p.read_text(encoding="utf-8")) if p.is_file() else []


def load_items(items_path: Path) -> list[dict[str, Any]]:
    return json.loads(items_path.read_text(encoding="utf-8"))
