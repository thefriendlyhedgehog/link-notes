#!/usr/bin/env python3
"""Build server/data/voices.json from Zelda Wiki's factual Voice Memory list.

Stores only index, id, speaker, number, title, place name, converted coordinates,
and layer — no copyrighted audio or dialogue transcripts.

TOTK HUD coordinates (hud_x, hud_y, hud_z) map to Link Notes world coordinates:
  x = hud_x (east)
  y = hud_z + 105 (up / altitude; HUD 0000 sea level is internal Y=+105)
  z = -hud_y (south)

Usage:
  python3 server/tools/build_voices.py
  python3 server/tools/build_voices.py --wikitext /path/to/raw.txt
"""
from __future__ import annotations

import argparse
import html
import json
import math
import re
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ITEMS_PATH = ROOT / "data" / "items.json"
OUT_PATH = ROOT / "data" / "voices.json"

WIKI_API = (
    "https://zeldawiki.wiki/w/api.php"
    "?action=parse&page=Voice_Memories_in_Tears_of_the_Kingdom"
    "&prop=wikitext&format=json"
)

# Section name -> (canonical speaker label, id prefix, layer, expected count)
SECTIONS = {
    "Rauru": ("Rauru", "rauru", "sky", 35),
    "Princess Zelda": ("Zelda", "zelda", "surface", 150),
    "Master Kohga": ("Master Kohga", "kohga", "depths", 55),
}

# Verified corrections for clear typos in community wiki HUD coordinates (hud_x, hud_y, hud_z).
COORD_FIXES: dict[str, tuple[int, int, int]] = {
    # Wiki lists 0365, -0165, 2298 (dropped digit in -1650; Crystal Refinery in Room of Awakening).
    "rauru_002": (365, -1650, 2298),
}

ENTRY_RE = re.compile(
    r"No\.''' <code>(\d+)</code>\}\}<br/>(?:\x27\x27\x27)?\[\[([^\]]+)\]\](?:\x27\x27\x27)?<hr/>\{\{Small\|(.*?)\}\}",
    re.S,
)
COORD_RE = re.compile(r"(-?\d{1,5})\s*,\s*(-?\d{1,5})\s*,\s*(-?\d{1,5})")


def clean_wiki_text(raw: str) -> str:
    """Strip basic wikitext links/formatting and decode HTML entities."""
    s = re.sub(r"\[\[(?:[^\]|]+\|)?([^\]]+)\]\]", r"\1", raw)
    s = re.sub(r"<[^>]+>", " ", s)
    s = re.sub(r"'''?", "", s)
    s = re.sub(r"\s+", " ", html.unescape(s)).strip()
    return s


def fetch_wikitext() -> str:
    req = urllib.request.Request(WIKI_API, headers={"User-Agent": "link-notes-dataset-builder/1.0"})
    with urllib.request.urlopen(req, timeout=30) as resp:
        data = json.loads(resp.read().decode("utf-8"))
    return data["parse"]["wikitext"]["*"]


def parse_voices(wikitext: str) -> list[dict]:
    parts = re.split(r"(?m)^====([^=]+)====$", wikitext)
    found: dict[str, list[dict]] = {}
    for i in range(1, len(parts), 2):
        sec_name = parts[i].strip()
        if sec_name not in SECTIONS:
            continue
        speaker, prefix, layer, expected = SECTIONS[sec_name]
        body = parts[i + 1]
        rows = []
        for num_s, link, meta in ENTRY_RE.findall(body):
            num = int(num_s)
            vid = f"{prefix}_{num:03d}"
            title = clean_wiki_text(link.split("|")[-1])
            meta_parts = re.split(r"<br\s*/?>", meta, maxsplit=1)
            place = clean_wiki_text(meta_parts[0]) if meta_parts else ""
            cm = COORD_RE.search(meta)
            if not cm:
                raise SystemExit(f"{vid} ({title}): missing coordinates in {meta!r}")
            hud_x, hud_y, hud_z = int(cm.group(1)), int(cm.group(2)), int(cm.group(3))
            if vid in COORD_FIXES:
                hud_x, hud_y, hud_z = COORD_FIXES[vid]
            rows.append({
                "id": vid,
                "speaker": speaker,
                "num": num,
                "name": title,
                "place": place,
                "x": hud_x,
                "y": hud_z + 105,
                "z": -hud_y,
                "layer": layer,
            })
        if len(rows) != expected:
            raise SystemExit(f"{sec_name}: expected {expected} entries, got {len(rows)}")
        rows.sort(key=lambda r: r["num"])
        if [r["num"] for r in rows] != list(range(1, expected + 1)):
            raise SystemExit(f"{sec_name}: non-contiguous numbering")
        found[sec_name] = rows

    ordered: list[dict] = []
    idx = 0
    for sec_name in ("Rauru", "Princess Zelda", "Master Kohga"):
        if sec_name not in found:
            raise SystemExit(f"missing section: {sec_name}")
        for row in found[sec_name]:
            ordered.append({"index": idx, **row})
            idx += 1
    return ordered


def check_outliers(voices: list[dict], items_path: Path) -> list[str]:
    """Compare voice memory places against exact-named landmarks in items.json."""
    if not items_path.is_file():
        return []
    items = json.loads(items_path.read_text(encoding="utf-8"))
    by_name: dict[str, list[dict]] = {}
    for it in items:
        nm = (it.get("name") or "").strip().lower()
        if nm:
            by_name.setdefault(nm, []).append(it)

    warnings: list[str] = []
    for v in voices:
        # Basic bounds checks
        if abs(v["x"]) > 5000 or abs(v["z"]) > 4000 or v["y"] < -2500 or v["y"] > 3500:
            warnings.append(f"OOB {v['id']} ({v['name']}): ({v['x']}, {v['y']}, {v['z']})")
        if v["layer"] == "sky" and v["y"] < 505:
            warnings.append(f"LOW_SKY {v['id']} ({v['name']}): y={v['y']}")
        if v["layer"] == "depths" and v["y"] > 0:
            warnings.append(f"HIGH_DEPTHS {v['id']} ({v['name']}): y={v['y']}")
        # Compare with matching named landmark on same layer when unambiguous
        matches = [
            it for it in by_name.get(v["place"].lower(), [])
            if it.get("layer") == v["layer"]
        ]
        if matches:
            nearest = min(
                math.hypot(v["x"] - it["x"], v["z"] - it["z"])
                for it in matches
            )
            if nearest > 800:
                warnings.append(
                    f"FAR {v['id']} ({v['name']} @ {v['place']}): {nearest:.0f}m from matching item "
                    f"({v['x']}, {v['y']}, {v['z']})"
                )
    return warnings


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--wikitext", type=Path, help="Read raw wikitext from file instead of fetching")
    ap.add_argument("--out", type=Path, default=OUT_PATH)
    ap.add_argument("--check-only", action="store_true")
    args = ap.parse_args()

    wt = args.wikitext.read_text(encoding="utf-8") if args.wikitext else fetch_wikitext()
    voices = parse_voices(wt)
    warnings = check_outliers(voices, ITEMS_PATH)
    print(f"Parsed {len(voices)} voices ({len(warnings)} warnings)")
    for w in warnings:
        print("  WARN:", w)

    if not args.check_only:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(voices, ensure_ascii=False, separators=(",", ":")) + "\n", encoding="utf-8")
        print(f"Wrote {args.out} ({args.out.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
