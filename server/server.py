#!/usr/bin/env python3
"""Local Link Notes web server + Switch 2 UDP telemetry + strictly read-only FTP sync."""
from __future__ import annotations

import base64
import ftplib
import hmac
import io
import json
import math
import mimetypes
import os
import re
import secrets
import socket
import struct
import tempfile
import threading
import time
import uuid
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any
from urllib.parse import parse_qs, unquote, urlparse
from urllib.request import Request, urlopen

import save_parser
import voices as voices_mod

ROOT = Path(__file__).resolve().parent
PUBLIC_DIR = ROOT / "public"
DATA_DIR = ROOT / "data"
DATA_PATH = DATA_DIR / "items.json"
ACTOR_NAMES_PATH = DATA_DIR / "actor_names.json"
MODS_PATH = DATA_DIR / "mods.json"
QUESTS_PATH = DATA_DIR / "quests.json"
VOICES_PATH = DATA_DIR / "voices.json"
VOICES_DIR = DATA_DIR / "voices"
NOTES_PATH = DATA_DIR / "notes.json"
CHOICE_PATH = DATA_DIR / "choice.json"
NOTES_AUDIO_DIR = DATA_DIR / "notes_audio"
NOTE_AUDIO_TYPES = ("audio/webm", "audio/ogg", "audio/mp4")
NOTE_AUDIO_MAX = 8 * 1024 * 1024
MAX_BODY = 64 * 1024 * 1024
MAX_BODY_UNPAIRED = 64 * 1024
MAX_DOWNLOAD = 8 * 1024 * 1024
ITEMBOX_PATH = DATA_DIR / "itembox.json"
AUTOBUILDS_PATH = DATA_DIR / "autobuilds.json"
AUTOBUILDS_BIN_DIR = DATA_DIR / "autobuilds"
PHOTOS_PATH = DATA_DIR / "photos.json"
PHOTOS_BIN_DIR = DATA_DIR / "photos"
LIVE_FLAGS_PATH = DATA_DIR / "live_flags.json"
AUTH_PATH = DATA_DIR / "auth.json"
SAVES_DIR = ROOT / "saves"
ZCMB_MAGIC = b"ZCMB"
ZPHO_MAGIC = b"ZPHO"

def _load_actor_names() -> dict[str, str]:
    try:
        if ACTOR_NAMES_PATH.is_file():
            data = json.loads(ACTOR_NAMES_PATH.read_text(encoding="utf-8"))
            if isinstance(data, dict):
                return {str(k): str(v) for k, v in data.items() if isinstance(v, str)}
    except (OSError, ValueError):
        pass
    return {}


ACTOR_NAMES: dict[str, str] = _load_actor_names()


def _actor_display_name(actor_id: str) -> str:
    return STATE.actor_name(actor_id)


def _enrich_itembox_record(it: dict[str, Any]) -> dict[str, Any]:
    out = dict(it)
    iid = str(out.get("item_id") or "")
    if iid and (not out.get("name") or out.get("name") == iid):
        out["name"] = _actor_display_name(iid)
    aid = str(out.get("attached_id") or "")
    if aid and not out.get("attached_name"):
        out["attached_name"] = _actor_display_name(aid)
    return out


DEFAULT_PORT = int(os.environ.get("PORT", "8765"))
DEFAULT_UDP_PORT = int(os.environ.get("UDP_PORT", "8766"))
DEFAULT_FTP_HOST = os.environ.get("SWITCH_FTP_HOST", "10.100.100.121")
DEFAULT_FTP_PORT = int(os.environ.get("SWITCH_FTP_PORT", "5000"))

MIME_EXTRA = {
    ".html": "text/html; charset=utf-8",
    ".css": "text/css; charset=utf-8",
    ".js": "application/javascript; charset=utf-8",
    ".json": "application/json; charset=utf-8",
    ".svg": "image/svg+xml",
    ".png": "image/png",
    ".webp": "image/webp",
    ".ico": "image/x-icon",
    ".webmanifest": "application/manifest+json",
}

TOTK_FOLDER_HINTS = (
    "tears",
    "kingdom",
    "totk",
    "0100f2c0115b6000",
    "0400f2c0115b6000",
    "0400f2c0115b6001",
)


def _read_json_list(path: Path) -> list[dict[str, Any]]:
    if not path.is_file():
        return []
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
        if isinstance(data, list):
            return data
    except OSError:
        return []
    except ValueError:
        pass
    # Keep the unreadable file: the next change would otherwise overwrite it with an empty list.
    path.replace(path.with_name(path.name + ".bad"))
    return []


def _write_json_list(path: Path, data: list[dict[str, Any]]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(".tmp")
    tmp.write_text(json.dumps(data, ensure_ascii=False, indent=2), encoding="utf-8")
    tmp.replace(path)


def _read_json_dict(path: Path) -> dict[str, Any]:
    if not path.is_file():
        return {}
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
        return data if isinstance(data, dict) else {}
    except (OSError, ValueError):
        return {}


def _write_json_obj(path: Path, data: Any) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(".tmp")
    tmp.write_text(json.dumps(data, indent=2, ensure_ascii=False), encoding="utf-8")
    tmp.replace(path)


def _load_auth() -> tuple[str, list[str]]:
    data = _read_json_dict(AUTH_PATH)
    tok = str(data.get("token") or "").strip()
    raw_sessions = data.get("sessions")
    sessions = [str(s).strip() for s in raw_sessions if isinstance(s, str) and len(s.strip()) >= 32] if isinstance(raw_sessions, list) else []
    if len(tok) < 32:
        tok = secrets.token_hex(32)
        _save_auth(tok, sessions)
    else:
        try:
            os.chmod(AUTH_PATH, 0o600)
        except OSError:
            pass
    return tok, sessions


def _save_auth(token: str, sessions: list[str]) -> None:
    _write_json_obj(AUTH_PATH, {"token": token, "sessions": sessions})
    try:
        os.chmod(AUTH_PATH, 0o600)
    except OSError:
        pass


def _infer_item_category(item_id: str) -> str:
    if item_id.startswith("Weapon_Bow"):
        return "Bow"
    if item_id.startswith("Weapon_Shield"):
        return "Shield"
    if item_id.startswith("Weapon_"):
        return "Weapon"
    if item_id.startswith("Item_Cook"):
        return "Food"
    if item_id.startswith("Armor_"):
        return "Armor"
    return "Material"


def _finite(val: Any) -> float:
    """NaN and infinity would make every later answer unreadable for the browser."""
    num = float(val)
    if not math.isfinite(num):
        raise ValueError("not a number")
    return num


def _store_bytes(path: Path, data: bytes) -> None:
    tmp = path.with_name(f"{path.name}.{uuid.uuid4().hex[:8]}.tmp")
    try:
        tmp.write_bytes(data)
        tmp.replace(path)
    finally:
        tmp.unlink(missing_ok=True)


def _sanitize_tsv_field(val: Any, max_len: int = 63) -> str:
    return re.sub(r"[\t\r\n]+", " ", str(val or "")).strip()[:max_len]


class Choice:
    """What the player follows, shared with the overlay on the Switch (LnChoicePacket in bridge/overlay_link.h).

    Every change gets a higher number, even ones from here and odd ones from the Switch: the newest
    counts on both. Same rules as android/.../Choice.java."""

    MAX_SKIPS = 64
    LIMITS = {"goal": 0xFFFFFFFF, "only": 9, "kinds": 511}

    def __init__(self, saved: Any = None) -> None:
        self.rev = 0
        self.values: dict[str, Any] = {"goal": 0, "only": 0, "kinds": 511, "skips": []}
        self.answered = 0.0
        if isinstance(saved, dict):
            try:
                v = int(saved.get("v", 1))
                self._set(saved, saved.get("rev", 0))
                if v < 2:  # from before Addison's signs had a switch: they start switched on
                    self.values["kinds"] |= 128
                if v < 3:  # from before Voice Memories had a switch: they start switched on
                    self.values["kinds"] |= 256
            except (ValueError, TypeError):
                pass

    def _set(self, o: dict[str, Any], rev: Any) -> None:
        """Takes the fields that `o` has. Nothing changes when one of them makes no sense."""
        new = {k: int(o.get(k, self.values[k])) for k in self.LIMITS}
        if any(not 0 <= new[k] <= top for k, top in self.LIMITS.items()) or not 0 <= int(rev) <= 0xFFFFFFFF:
            raise ValueError("out of range")
        skips = list(o.get("skips", self.values["skips"]))[-self.MAX_SKIPS:]
        if not all(isinstance(s, str) and re.fullmatch("[0-9a-f]{16}", s) for s in skips):
            raise ValueError("not a key")
        self.values = {**new, "skips": skips}
        self.rev = int(rev)

    def change(self, o: dict[str, Any]) -> bool:
        """A change made in the app: whole fields, or one step that leaves the rest as it is here, where the
        Switch may have changed it since the app looked. `skip` is one key, `unskip` a quest's flag in hex
        (all its places), `on` and `off` are bits of `kinds`."""
        before = self.values
        o = dict(o)
        if "skip" in o or "unskip" in o:
            key, gone = o.get("skip"), o.get("unskip")
            if "skips" in o or (gone is not None and not re.fullmatch("[0-9a-f]{8}", gone)):
                raise ValueError("bad skip")
            skips = [s for s in before["skips"] if gone is None or not s.startswith(gone)]
            o["skips"] = skips if "skip" not in o or key in skips else [*skips, key]
        if "on" in o or "off" in o:
            on, off = int(o.get("on", 0)), int(o.get("off", 0))
            if "kinds" in o or on < 0 or off < 0:
                raise ValueError("bad kinds")
            o["kinds"] = (before["kinds"] | on) & ~off
        self._set(o, self.rev)
        if self.values == before:
            return False
        self.rev += 1 if self.rev % 2 else 2
        return True

    def take(self, o: dict[str, Any]) -> bool:
        """The Switch's copy. True when it is newer and was taken."""
        if int(o.get("rev", 0)) <= self.rev:
            return False
        self._set(o, o["rev"])
        return True

    def answer(self, theirs: int, token: str, now: float) -> str | None:
        """What to answer when the Switch says which number it has. At most once a second."""
        if theirs == self.rev or 0 <= now - self.answered < 1:
            return None
        self.answered = now
        if theirs > self.rev:
            return f"LNWANT\ntoken={token}\n"
        v = self.values
        return (f"LNCHOICE\ntoken={token}\nrev={self.rev:x}\ngoal={v['goal']:x}\nonly={v['only']:x}\n"
                f"kinds={v['kinds']:x}\nskips={','.join(v['skips'])}\n")

    def json(self) -> dict[str, Any]:
        return {"rev": self.rev, **self.values}


class AppState:
    """Thread-safe container for TOTK items, active save state, notes/sharing, and UDP telemetry."""

    def __init__(self) -> None:
        self.lock = threading.Lock()
        self.items: list[dict[str, Any]] = save_parser.load_items(DATA_PATH)
        self.items_json_bytes: bytes = DATA_PATH.read_bytes()
        self.overlay: dict[str, Any] = save_parser.load_mods(MODS_PATH)
        self.quests: list[dict[str, Any]] = save_parser.load_quests(QUESTS_PATH)
        self.overlay_json_bytes: bytes = json.dumps(self.overlay, ensure_ascii=False).encode("utf-8")
        self.summary: dict[str, Any] = save_parser.empty_summary(self.items, self.overlay)
        self.last_sync: dict[str, Any] = {"method": None, "filename": None, "timestamp": None}
        self.live: dict[str, Any] = {
            "active": False,
            "x": 0.0,
            "y": 0.0,
            "z": 0.0,
            "fx": 0.0,
            "fy": 0.0,
            "fz": -1.0,
            "layer": "surface",
            "heading": 0.0,
            "ts": None,
            "epoch": 0.0,
            "source": "none",
            "packet_count": 0,
            "last_event": None,
            "memory_action": None,
            "active_memory_id": None,
        }
        self.notes: list[dict[str, Any]] = _read_json_list(NOTES_PATH)
        self.itembox: list[dict[str, Any]] = _read_json_list(ITEMBOX_PATH)
        self.autobuilds: list[dict[str, Any]] = _read_json_list(AUTOBUILDS_PATH)
        self.photos: list[dict[str, Any]] = _read_json_list(PHOTOS_PATH)
        self.live_flags: dict[str, Any] = _read_json_dict(LIVE_FLAGS_PATH)
        self.choice = Choice(_read_json_dict(CHOICE_PATH))
        self.voices = voices_mod.VoiceManager(VOICES_PATH, VOICES_DIR)
        self.token, self.sessions = _load_auth()
        self.pair_code: str | None = None
        self.pair_code_expires: float = 0.0
        self.pair_attempts: int = 0
        self.switch_pair_expires: float = 0.0
        self.pending_withdraw_batches: dict[str, list[str]] = {}
        self.sharing_rev: int = 1
        SAVES_DIR.mkdir(parents=True, exist_ok=True)
        AUTOBUILDS_BIN_DIR.mkdir(parents=True, exist_ok=True)
        PHOTOS_BIN_DIR.mkdir(parents=True, exist_ok=True)
        self._load_latest_local_save()

    def _detected_mods(self) -> list[dict[str, Any]]:
        on = {m["id"] for m in self.summary.get("mods", []) if m["detected"]}
        return [m for m in self.overlay["mods"] if m["id"] in on]

    def actor_names(self) -> dict[str, str]:
        """Stock item names plus the names used by mods detected in the loaded save."""
        names = dict(ACTOR_NAMES)
        for m in reversed(self._detected_mods()):  # first listed mod wins
            names.update(m.get("names", {}))
        return names

    def actor_name(self, actor_id: str) -> str:
        for m in self._detected_mods():
            if actor_id in m.get("names", {}):
                return m["names"][actor_id]
        if actor_id in ACTOR_NAMES:
            return ACTOR_NAMES[actor_id]
        return next((m["names"][actor_id] for m in self.overlay["mods"] if actor_id in m.get("names", {})), actor_id)

    def _load_latest_local_save(self) -> None:
        files = sorted(
            [p for p in SAVES_DIR.iterdir() if p.is_file() and p.suffix.lower() in (".sav", ".zip")],
            key=lambda p: p.stat().st_mtime,
            reverse=True,
        )
        for p in files:
            try:
                parsed = save_parser.parse_save_bytes(p.read_bytes(), self.items, self.overlay, self.quests)
                self.summary = parsed
                mtime = p.stat().st_mtime
                self.last_sync = {
                    "method": "local_cache",
                    "filename": p.name,
                    "timestamp": datetime.fromtimestamp(mtime, tz=timezone.utc).isoformat(),
                }
                if parsed.get("player"):
                    self.live.update({
                        "active": True,
                        "x": parsed["player"]["x"],
                        "y": parsed["player"]["y"],
                        "z": parsed["player"]["z"],
                        "layer": parsed["player"]["layer"],
                        "ts": self.last_sync["timestamp"],
                        "epoch": mtime,
                        "source": "save_pos",
                    })
                return
            except save_parser.SaveError:
                continue

    def apply_save(self, raw_bytes: bytes, filename: str, method: str) -> dict[str, Any]:
        parsed = save_parser.parse_save_bytes(raw_bytes, self.items, self.overlay, self.quests)
        safe_name = re.sub(r"[^A-Za-z0-9._-]", "_", Path(filename).name) or "progress.sav"
        if safe_name.startswith("live_slot_"):
            dest = SAVES_DIR / "latest_live_progress.sav"
            method = "live_bridge"
        else:
            stamp = datetime.now().strftime("%Y%m%d_%H%M%S")
            dest = SAVES_DIR / f"{stamp}_{safe_name}"
        _store_bytes(dest, raw_bytes)
        now_dt = datetime.now(timezone.utc)
        now_iso = now_dt.isoformat()
        with self.lock:
            self.summary = parsed
            self.last_sync = {"method": method, "filename": dest.name, "timestamp": now_iso}
            if parsed.get("player") and self.live.get("source") in ("none", "save_pos"):
                self.live.update({
                    "active": True,
                    "x": parsed["player"]["x"],
                    "y": parsed["player"]["y"],
                    "z": parsed["player"]["z"],
                    "layer": parsed["player"]["layer"],
                    "ts": now_iso,
                    "epoch": now_dt.timestamp(),
                    "source": "save_pos",
                })
        return self.get_state()

    def create_pair_code(self, ttl_seconds: int = 120) -> dict[str, Any]:
        code = f"{secrets.randbelow(1000000):06d}"
        now = time.monotonic()
        with self.lock:
            self.pair_code = code
            self.pair_code_expires = now + ttl_seconds
            self.pair_attempts = 0
        return {
            "code": code,
            "formatted": f"{code[:3]}-{code[3:]}",
            "expires_in": ttl_seconds,
        }

    def redeem_pair_code(self, raw_code: str) -> str | None:
        normalized = re.sub(r"[\s-]+", "", str(raw_code or ""))
        if not re.fullmatch(r"\d{6}", normalized):
            return None
        now = time.monotonic()
        with self.lock:
            if not self.pair_code or now > self.pair_code_expires:
                self.pair_code = None
                self.pair_code_expires = 0.0
                self.pair_attempts = 0
                return None
            if hmac.compare_digest(normalized, self.pair_code):
                self.pair_code = None
                self.pair_code_expires = 0.0
                self.pair_attempts = 0
                session_tok = secrets.token_hex(32)
                self.sessions.append(session_tok)
                if len(self.sessions) > 32:
                    self.sessions = self.sessions[-32:]
                _save_auth(self.token, self.sessions)
                return session_tok
            self.pair_attempts += 1
            if self.pair_attempts >= 5:
                self.pair_code = None
                self.pair_code_expires = 0.0
                self.pair_attempts = 0
            return None

    def get_state(self) -> dict[str, Any]:
        lan = _lan_ip()
        with self.lock:
            return {
                **self.summary,
                "last_sync": dict(self.last_sync),
                "ftp_defaults": {"host": DEFAULT_FTP_HOST, "port": DEFAULT_FTP_PORT, "user": "anonymous"},
                "udp_port": DEFAULT_UDP_PORT,
                "lan_ip": lan,
                "paired_devices": len(self.sessions),
                "live": dict(self.live),
                "live_flags": {
                    k: {
                        "size": int(v.get("size", 0)),
                        "total_bits": int(v.get("total_bits", int(v.get("size", 0)) * 8)),
                        "bits_set": int(v.get("bits_set", 0)),
                        "ts": v.get("ts"),
                    }
                    for k, v in self.live_flags.items()
                    if isinstance(v, dict)
                },
            }

    def update_live_flags(
        self, cat: str, total_sz: int, off: int, hex_data: str, total_bits: int = 0
    ) -> None:
        cat_key = re.sub(r"[^A-Za-z0-9_.-]", "_", cat or "unknown")[:32]
        if total_sz <= 0 or total_sz > 65536 or off < 0:
            return
        try:
            chunk = bytes.fromhex(hex_data)
        except ValueError:
            return
        now_dt = datetime.now(timezone.utc)
        now_iso = now_dt.isoformat()
        with self.lock:
            entry = self.live_flags.get(cat_key)
            existing = b""
            prev_bits = 0
            if isinstance(entry, dict):
                prev_bits = int(entry.get("total_bits") or 0)
                if entry.get("hex"):
                    try:
                        existing = bytes.fromhex(str(entry["hex"]))
                    except ValueError:
                        existing = b""
            buf = bytearray(total_sz)
            copy_n = min(len(existing), total_sz)
            if copy_n:
                buf[:copy_n] = existing[:copy_n]
            end = min(off + len(chunk), total_sz)
            if off < end:
                buf[off:end] = chunk[: end - off]
            bits_set = sum(b.bit_count() for b in buf)
            self.live_flags[cat_key] = {
                "size": total_sz,
                "total_bits": total_bits if total_bits > 0 else (prev_bits or total_sz * 8),
                "bits_set": bits_set,
                "ts": now_iso,
                "hex": buf.hex(),
            }
            _write_json_obj(LIVE_FLAGS_PATH, self.live_flags)
            self.live["packet_count"] = int(self.live.get("packet_count", 0)) + 1
            self.live["ts"] = now_iso
            self.live["epoch"] = now_dt.timestamp()
            self.live["last_event"] = f"flags:{cat_key}"

    def update_live(self, payload: dict[str, Any], from_udp: bool = False) -> dict[str, Any]:
        now_dt = datetime.now(timezone.utc)
        now_iso = now_dt.isoformat()
        ptype = str(payload.get("type", "pos"))
        with self.lock:
            if ptype == "memory" or (ptype in ("save_flags", "ugc") and from_udp):
                if from_udp:
                    self.live["packet_count"] = int(self.live.get("packet_count", 0)) + 1
                self.live["ts"] = now_iso
                self.live["epoch"] = now_dt.timestamp()
                if ptype == "memory":
                    action = str(payload.get("action") or "").strip().lower()
                    if action not in ("play", "stop"):
                        mid_raw = payload.get("memory_id")
                        action = "play" if (isinstance(mid_raw, int) and mid_raw >= 0) else "stop"
                    self.live["memory_action"] = action
                    if action == "play" and payload.get("memory_id") is not None:
                        try:
                            self.live["active_memory_id"] = int(payload["memory_id"])
                        except (TypeError, ValueError):
                            self.live["active_memory_id"] = None
                    else:
                        self.live["active_memory_id"] = None
                    self.live["last_event"] = f"memory:{action}"
                else:
                    self.live["last_event"] = (
                        f"ugc:{payload.get('op', 'event')}" if ptype == "ugc" else ptype
                    )
                return dict(self.live)

            x, y, z, fx, fy, fz = (
                _finite(payload.get(k, self.live.get(k, d)))
                for k, d in (("x", 0.0), ("y", 150.0), ("z", 0.0), ("fx", 0.0), ("fy", 0.0), ("fz", -1.0))
            )

            layer = payload.get("layer")
            if layer not in ("sky", "surface", "depths"):
                layer = save_parser.layer_at(y)

            if "heading" in payload and not from_udp:
                heading = _finite(payload["heading"]) % 360.0
            elif fx != 0.0 or fz != 0.0:
                heading = (math.degrees(math.atan2(fx, -fz)) + 360.0) % 360.0
            else:
                heading = float(self.live.get("heading", 0.0))

            self.live = {
                "active": bool(payload.get("active", True)),
                "x": round(x, 2),
                "y": round(y, 2),
                "z": round(z, 2),
                "fx": round(fx, 3),
                "fy": round(fy, 3),
                "fz": round(fz, 3),
                "layer": layer,
                "heading": round(heading, 1),
                "ts": now_iso,
                "epoch": now_dt.timestamp(),
                "source": "switch2_udp" if from_udp else str(payload.get("source", "manual")),
                "packet_count": int(self.live.get("packet_count", 0)) + (1 if from_udp else 0),
                "last_event": ptype if from_udp else self.live.get("last_event"),
                "memory_action": self.live.get("memory_action"),
                "active_memory_id": self.live.get("active_memory_id"),
            }
            return dict(self.live)

    def toggle_itembox_withdraw(self, rid: str) -> dict[str, Any] | None:
        with self.lock:
            for it in self.itembox:
                if it.get("id") == rid:
                    it["will_withdraw"] = not bool(it.get("will_withdraw", False))
                    self.sharing_rev += 1
                    _write_json_list(ITEMBOX_PATH, self.itembox)
                    return dict(it)
        return None

    def bridge_itembox_insert_tsv(self, text: str) -> int:
        now_iso = datetime.now(timezone.utc).isoformat()
        with self.lock:
            for line in text.splitlines():
                if not line.strip():
                    continue
                parts = line.split("\t")
                item_id = _sanitize_tsv_field(parts[0] if len(parts) > 0 else "", 63)
                if not item_id:
                    continue
                attached_id = _sanitize_tsv_field(parts[1] if len(parts) > 1 else "", 63)
                try:
                    cur_dur = int(parts[2]) if len(parts) > 2 and parts[2].strip() else -1
                except ValueError:
                    cur_dur = -1
                try:
                    max_dur = int(parts[3]) if len(parts) > 3 and parts[3].strip() else -1
                except ValueError:
                    max_dur = -1
                ex_type = _sanitize_tsv_field(parts[4] if len(parts) > 4 else "", 63)
                try:
                    ex_val = int(parts[5]) if len(parts) > 5 and parts[5].strip() else 0
                except ValueError:
                    ex_val = 0
                try:
                    extra_life = int(parts[6]) if len(parts) > 6 and parts[6].strip() else 0
                except ValueError:
                    extra_life = 0
                has_extra = len(parts) > 7 and parts[7].strip() in ("1", "true", "True")
                rec = {
                    "id": uuid.uuid4().hex[:12],
                    "item_id": item_id,
                    "name": _actor_display_name(item_id),
                    "category": _infer_item_category(item_id),
                    "qty": 1,
                    "attached_id": attached_id,
                    "attached_name": _actor_display_name(attached_id) if attached_id else "",
                    "cur_durability": cur_dur,
                    "max_durability": max_dur,
                    "ex_effect_type": ex_type,
                    "ex_effect_value": ex_val,
                    "record_extra_life": extra_life,
                    "has_record_extra_life": has_extra,
                    "bonus": f"{ex_type} +{ex_val}" if ex_type else "",
                    "will_withdraw": False,
                    "source": "game",
                    "created_at": now_iso,
                }
                self.itembox.append(rec)
            self.sharing_rev += 1
            _write_json_list(ITEMBOX_PATH, self.itembox)
            return len(self.itembox)

    def bridge_itembox_withdraw_tsv(self) -> str:
        with self.lock:
            selected = [it for it in self.itembox if bool(it.get("will_withdraw"))][:10]
            batch_id = uuid.uuid4().hex[:12]
            self.pending_withdraw_batches[batch_id] = [str(it.get("id") or "") for it in selected]
            while len(self.pending_withdraw_batches) > 16:
                oldest = next(iter(self.pending_withdraw_batches))
                self.pending_withdraw_batches.pop(oldest, None)
            lines = [f"BATCH {batch_id} 0"]
            for it in selected:
                item_id = _sanitize_tsv_field(it.get("item_id") or it.get("name") or "")
                if not item_id:
                    continue
                attached_id = _sanitize_tsv_field(it.get("attached_id") or "")
                cur_dur = int(it.get("cur_durability", -1))
                max_dur = int(it.get("max_durability", -1))
                ex_type = _sanitize_tsv_field(it.get("ex_effect_type") or "")
                ex_val = int(it.get("ex_effect_value", 0))
                extra_life = int(it.get("record_extra_life", 0))
                has_extra = 1 if bool(it.get("has_record_extra_life", False)) else 0
                lines.append(
                    f"{item_id}\t{attached_id}\t{cur_dur}\t{max_dur}\t{ex_type}\t{ex_val}\t{extra_life}\t{has_extra}"
                )
            return "\n".join(lines) + "\n"

    def bridge_itembox_ack(self, batch_id: str) -> None:
        with self.lock:
            ids = self.pending_withdraw_batches.pop(batch_id.strip(), None)
            if ids:
                id_set = set(ids)
                self.itembox = [it for it in self.itembox if it.get("id") not in id_set]
                self.sharing_rev += 1
                _write_json_list(ITEMBOX_PATH, self.itembox)

    def import_hyruleworks(self, url_or_id: str) -> dict[str, Any]:
        s = url_or_id.strip()
        if not s:
            raise ValueError("Enter a HyruleWorks URL or build ID")
        if s.isdigit():
            page_url = f"https://www.hyruleworks.com/builds/{s}"
        elif not s.startswith(("http://", "https://")):
            page_url = f"https://{s}"
        else:
            page_url = s

        def fetch(u: str) -> bytes:
            req = Request(u, headers={"User-Agent": "LinkNotes/1.1"})
            with urlopen(req, timeout=15) as resp:
                data = resp.read(MAX_DOWNLOAD + 1)
                if len(data) > MAX_DOWNLOAD:
                    raise ValueError("That download is too large")
                return data

        cai_url = page_url if ".cai" in page_url.lower() else None
        build_name = "HyruleWorks Build"
        if cai_url is None:
            html = fetch(page_url).decode("utf-8", errors="replace")
            tm = re.search(r"<title[^>]*>(.*?)(?:\s*\||</title>)", html, re.I | re.S)
            if tm:
                t = re.sub(r"\s+", " ", tm.group(1)).strip()
                if t:
                    build_name = t
            cm = re.search(r"https://[^\s\"'<>\\]+\.cai", html)
            if not cm:
                raise ValueError("No .cai blueprint found on that HyruleWorks page")
            cai_url = cm.group(0)

        raw = fetch(cai_url)
        if len(raw) < 6688 or raw[:6] != b"CmbAct":
            raise ValueError(f"Downloaded file is not a valid CmbAct .cai ({len(raw)} B)")

        body_bytes = raw[:6688]
        if len(raw) >= 6712:
            cam_pos = list(struct.unpack_from("<3I", raw, 6688))
            cam_at = list(struct.unpack_from("<3I", raw, 6700))
        else:
            cam_pos = [0, 0, 0]
            cam_at = [0, 0, 0]

        actor_count = raw[9]
        rid = uuid.uuid4().hex[:12]
        AUTOBUILDS_BIN_DIR.mkdir(parents=True, exist_ok=True)
        (AUTOBUILDS_BIN_DIR / f"{rid}.bin").write_bytes(body_bytes)

        rec = {
            "id": rid,
            "name": build_name[:80],
            "parts": f"HyruleWorks ({actor_count} parts, 6688 B)",
            "cost": actor_count * 3,
            "notes": page_url[:400],
            "body_size": 6688,
            "has_blob": True,
            "has_thumb": False,
            "thumb_ext": "",
            "camera_pos_u32": cam_pos,
            "camera_at_u32": cam_at,
            "will_receive": True,
            "source": "hyruleworks",
            "created_at": datetime.now(timezone.utc).isoformat(),
        }
        with self.lock:
            self.autobuilds.insert(0, rec)
            self.sharing_rev += 1
            _write_json_list(AUTOBUILDS_PATH, self.autobuilds)
        return rec

    def bridge_combine_create(self, raw: bytes) -> dict[str, Any]:
        if len(raw) < 40:
            raise ValueError("Payload too short for ZCMB header")
        magic, body_size, thumb_size, _reserved, cpx, cpy, cpz, cax, cay, caz = struct.unpack_from(
            "<4sIII3I3I", raw, 0
        )
        if magic != ZCMB_MAGIC:
            raise ValueError("Invalid ZCMB magic")
        if body_size <= 0 or 40 + body_size + thumb_size > len(raw):
            raise ValueError("Invalid ZCMB payload sizes")

        body_bytes = raw[40 : 40 + body_size]
        thumb_bytes = raw[40 + body_size : 40 + body_size + thumb_size] if thumb_size > 0 else b""
        rid = uuid.uuid4().hex[:12]
        AUTOBUILDS_BIN_DIR.mkdir(parents=True, exist_ok=True)
        (AUTOBUILDS_BIN_DIR / f"{rid}.bin").write_bytes(body_bytes)

        thumb_ext = ""
        if thumb_size > 0:
            thumb_ext = "png" if thumb_bytes.startswith(b"\x89PNG\r\n\x1a\n") else "jpg"
            (AUTOBUILDS_BIN_DIR / f"{rid}.{thumb_ext}").write_bytes(thumb_bytes)

        now_iso = datetime.now(timezone.utc).isoformat()
        with self.lock:
            rec = {
                "id": rid,
                "name": f"Autobuild #{len(self.autobuilds) + 1}",
                "parts": f"Binary blueprint ({body_size} B)",
                "cost": 0,
                "notes": "",
                "body_size": int(body_size),
                "has_thumb": thumb_size > 0,
                "thumb_ext": thumb_ext,
                "camera_pos_u32": [int(cpx), int(cpy), int(cpz)],
                "camera_at_u32": [int(cax), int(cay), int(caz)],
                "will_receive": False,
                "source": "game",
                "created_at": now_iso,
            }
            self.autobuilds.insert(0, rec)
            self.sharing_rev += 1
            _write_json_list(AUTOBUILDS_PATH, self.autobuilds)
            return dict(rec)

    def toggle_autobuild_receive(self, rid: str) -> dict[str, Any] | None:
        with self.lock:
            for ab in self.autobuilds:
                if ab.get("id") == rid:
                    ab["will_receive"] = not bool(ab.get("will_receive", False))
                    self.sharing_rev += 1
                    _write_json_list(AUTOBUILDS_PATH, self.autobuilds)
                    return dict(ab)
        return None

    def bridge_combine_list_ids(self) -> list[str]:
        with self.lock:
            ids: list[str] = []
            for ab in self.autobuilds:
                rid = str(ab.get("id") or "")
                if (
                    bool(ab.get("will_receive"))
                    and re.fullmatch(r"[A-Za-z0-9_-]{1,32}", rid)
                    and (AUTOBUILDS_BIN_DIR / f"{rid}.bin").is_file()
                ):
                    ids.append(rid)
            return ids

    def bridge_combine_get_blob(self, rid: str) -> bytes | None:
        if not re.fullmatch(r"[A-Za-z0-9_-]{1,32}", rid):
            return None
        with self.lock:
            rec = next((ab for ab in self.autobuilds if ab.get("id") == rid), None)
            if not rec:
                return None
            cpos = [int(x) & 0xFFFFFFFF for x in (rec.get("camera_pos_u32") or [0, 0, 0])[:3]]
            cat = [int(x) & 0xFFFFFFFF for x in (rec.get("camera_at_u32") or [0, 0, 0])[:3]]
            while len(cpos) < 3:
                cpos.append(0)
            while len(cat) < 3:
                cat.append(0)
        bin_path = AUTOBUILDS_BIN_DIR / f"{rid}.bin"
        if not bin_path.is_file():
            return None
        body_bytes = bin_path.read_bytes()
        hdr = struct.pack("<4sI3I3I", ZCMB_MAGIC, len(body_bytes), *cpos, *cat)
        return hdr + body_bytes

    def bridge_combine_ack(self, rid: str) -> None:
        clean_id = rid.strip()
        with self.lock:
            for ab in self.autobuilds:
                if ab.get("id") == clean_id:
                    ab["will_receive"] = False
                    self.sharing_rev += 1
                    _write_json_list(AUTOBUILDS_PATH, self.autobuilds)
                    return

    def get_autobuild_thumb(self, rid: str) -> tuple[bytes, str] | None:
        if not re.fullmatch(r"[A-Za-z0-9_-]{1,32}", rid):
            return None
        with self.lock:
            rec = next((ab for ab in self.autobuilds if ab.get("id") == rid), None)
            ext = str(rec.get("thumb_ext") or "") if rec else ""
        candidates = [ext] if ext in ("png", "jpg") else ["png", "jpg"]
        for c in candidates:
            p = AUTOBUILDS_BIN_DIR / f"{rid}.{c}"
            if p.is_file():
                ctype = "image/png" if c == "png" else "image/jpeg"
                return p.read_bytes(), ctype
        return None

    def delete_autobuild_files(self, rid: str) -> None:
        if not re.fullmatch(r"[A-Za-z0-9_-]{1,32}", rid):
            return
        for ext in ("bin", "png", "jpg"):
            p = AUTOBUILDS_BIN_DIR / f"{rid}.{ext}"
            try:
                if p.is_file():
                    p.unlink()
            except OSError:
                pass

    def bridge_photo_create(self, raw: bytes) -> dict[str, Any]:
        if len(raw) < 20:
            raise ValueError("Payload too short for ZPHO header")
        magic, image_size, width, height, captured_offset = struct.unpack_from("<4sIIII", raw, 0)
        if magic != ZPHO_MAGIC:
            raise ValueError("Invalid ZPHO magic")
        if image_size <= 0 or 20 + image_size > len(raw):
            raise ValueError("Invalid ZPHO image size")
        img_bytes = raw[20 : 20 + image_size]
        ext = "png" if img_bytes.startswith(b"\x89PNG\r\n\x1a\n") else "jpg"
        rid = uuid.uuid4().hex[:12]
        PHOTOS_BIN_DIR.mkdir(parents=True, exist_ok=True)
        (PHOTOS_BIN_DIR / f"{rid}.{ext}").write_bytes(img_bytes)
        now_iso = datetime.now(timezone.utc).isoformat()
        rec = {
            "id": rid,
            "width": int(width),
            "height": int(height),
            "image_size": int(image_size),
            "captured_offset": int(captured_offset),
            "ext": ext,
            "source": "game",
            "created_at": now_iso,
        }
        with self.lock:
            self.photos.insert(0, rec)
            self.sharing_rev += 1
            _write_json_list(PHOTOS_PATH, self.photos)
            return dict(rec)

    def get_photo_image(self, rid: str) -> tuple[bytes, str] | None:
        if not re.fullmatch(r"[A-Za-z0-9_-]{1,32}", rid):
            return None
        with self.lock:
            rec = next((p for p in self.photos if p.get("id") == rid), None)
            ext = str(rec.get("ext") or "") if rec else ""
        candidates = [ext] if ext in ("png", "jpg") else ["jpg", "png"]
        for c in candidates:
            p = PHOTOS_BIN_DIR / f"{rid}.{c}"
            if p.is_file():
                ctype = "image/png" if c == "png" else "image/jpeg"
                return p.read_bytes(), ctype
        return None

    def delete_photo_files(self, rid: str) -> None:
        if not re.fullmatch(r"[A-Za-z0-9_-]{1,32}", rid):
            return
        for ext in ("jpg", "png"):
            p = PHOTOS_BIN_DIR / f"{rid}.{ext}"
            try:
                if p.is_file():
                    p.unlink()
            except OSError:
                pass

    def _add_record(self, attr: str, path: Path, record: dict[str, Any]) -> dict[str, Any]:
        with self.lock:
            lst: list[dict[str, Any]] = getattr(self, attr)
            lst.insert(0, record)
            self.sharing_rev += 1
            _write_json_list(path, lst)
            return record

    def _delete_record(self, attr: str, path: Path, rid: str) -> bool:
        with self.lock:
            lst: list[dict[str, Any]] = getattr(self, attr)
            new_lst = [x for x in lst if x.get("id") != rid]
            if len(new_lst) == len(lst):
                return False
            setattr(self, attr, new_lst)
            self.sharing_rev += 1
            _write_json_list(path, new_lst)
            return True


def _safe_note_id(rid: str) -> str:
    return "".join(c for c in rid if c.isalnum() or c in "_-") or "_"


def _lan_ip() -> str:
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("10.100.100.121", 80))
        ip = s.getsockname()[0]
        s.close()
        return ip
    except OSError:
        return "127.0.0.1"


STATE = AppState()


def udp_listener(udp_port: int) -> None:
    """Receive live Link telemetry JSON packets from porter-s2-bridge."""
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    sock.bind(("0.0.0.0", udp_port))
    while True:
        try:
            data, addr = sock.recvfrom(2048)
            payload = json.loads(data.decode("utf-8", "replace"))
            if isinstance(payload, dict):
                tok = str(payload.get("tok") or "")
                if payload.get("type") == "discover":
                    now = time.time()
                    window_open = now < STATE.switch_pair_expires
                    known_tok = bool(tok) and hmac.compare_digest(tok, STATE.token)
                    if window_open or known_tok:
                        reply = (
                            f"ZNPAIR\nhost={_lan_ip()}\nport={udp_port}\n"
                            f"http_port={DEFAULT_PORT}\ntoken={STATE.token}\n"
                        ).encode("utf-8")
                        sock.sendto(reply, addr)
                        if window_open:
                            STATE.switch_pair_expires = 0.0
                    continue
                if not hmac.compare_digest(tok, STATE.token):
                    continue
                if payload.get("type") == "flags":
                    STATE.update_live_flags(
                        str(payload.get("cat") or "unknown"),
                        int(payload.get("sz") or 0),
                        int(payload.get("off") or 0),
                        str(payload.get("hex") or ""),
                        int(payload.get("bits") or 0),
                    )
                elif payload.get("type") == "choice":
                    with STATE.lock:
                        if STATE.choice.take(payload):
                            _write_json_list(CHOICE_PATH, {**STATE.choice.json(), "v": 3})
                elif payload.get("type") == "voices":
                    STATE.voices.take(payload)
                else:
                    STATE.update_live(payload, from_udp=True)
                    if "ch" in payload:
                        with STATE.lock:
                            answer = STATE.choice.answer(int(payload["ch"]), STATE.token, time.time())
                        if answer:
                            sock.sendto(answer.encode("utf-8"), addr)
                    if "vr" in payload:
                        vanswer = STATE.voices.answer(int(payload["vr"]), STATE.token, time.time())
                        if vanswer:
                            sock.sendto(vanswer.encode("utf-8"), addr)
        except Exception:
            continue


def _parse_multipart_file(content_type: str, body: bytes) -> tuple[bytes, str] | None:
    m = re.search(r"boundary=([^;\s]+)", content_type)
    if not m:
        return None
    boundary = m.group(1).strip('"').encode("latin-1")
    delim = b"--" + boundary
    for part in body.split(delim):
        if b"\r\n\r\n" not in part:
            continue
        head_raw, payload = part.split(b"\r\n\r\n", 1)
        head = head_raw.decode("utf-8", "replace")
        if "filename=" not in head:
            continue
        fn_match = re.search(r'filename="([^"]*)"', head)
        filename = fn_match.group(1) if fn_match else "upload.bin"
        if payload.endswith(b"\r\n"):
            payload = payload[:-2]
        return payload, filename
    return None


def _ftp_list_entries(ftp: ftplib.FTP, path: str) -> list[tuple[str, bool, str]]:
    lines: list[str] = []
    ftp.cwd(path)
    ftp.retrlines("LIST", lines.append)
    out: list[tuple[str, bool, str]] = []
    for line in lines:
        parts = line.split(None, 8)
        if len(parts) < 9:
            continue
        perms, name = parts[0], parts[8].strip()
        if name in (".", ".."):
            continue
        out.append((name, perms.startswith("d"), line))
    return out


def pull_totk_save_ftp(host: str, port: int, user: str, password: str) -> tuple[bytes, str]:
    """Strictly read-only FTP pull of the newest TOTK JKSV backup or progress.sav."""
    ftp = ftplib.FTP()
    ftp.connect(host, port, timeout=8)
    try:
        ftp.login(user or "anonymous", password or "anonymous")
        ftp.set_pasv(True)
        root_entries = _ftp_list_entries(ftp, "/JKSV")
        totk_dirs = [
            name for name, is_dir, _ in root_entries
            if is_dir and any(h in name.lower() for h in TOTK_FOLDER_HINTS)
        ]
        if not totk_dirs:
            found = [name for name, is_dir, _ in root_entries if is_dir]
            raise save_parser.SaveError(
                f"No TOTK folder found in /JKSV/ (found: {', '.join(found) or 'none'}). "
                "Please dump your TOTK save in JKSV first."
            )

        candidates: list[tuple[str, str]] = []
        for d in totk_dirs:
            folder = f"/JKSV/{d}"
            entries = _ftp_list_entries(ftp, folder)
            for name, is_dir, _ in entries:
                if not is_dir and (name.lower().endswith(".zip") or name.lower() == "progress.sav"):
                    candidates.append((f"{folder}/{name}", name))
                elif is_dir and (name.lower().startswith("slot_") or name.lower() == "save"):
                    sub = _ftp_list_entries(ftp, f"{folder}/{name}")
                    for sname, sis_dir, _ in sub:
                        if not sis_dir and sname.lower() == "progress.sav":
                            candidates.append((f"{folder}/{name}/{sname}", f"{name}_{sname}"))

        if not candidates:
            raise save_parser.SaveError(
                f"Found TOTK folder(s) ({', '.join(totk_dirs)}) in /JKSV/, but no .zip or progress.sav inside."
            )

        candidates.sort(key=lambda x: x[1], reverse=True)
        remote_path, local_name = candidates[0]

        buf = io.BytesIO()
        ftp.retrbinary(f"RETR {remote_path}", buf.write)
        return buf.getvalue(), local_name
    finally:
        try:
            ftp.quit()
        except Exception:
            ftp.close()


class NotesHandler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    timeout = 30  # a device that stops halfway must not keep a thread forever

    def log_message(self, format: str, *args: Any) -> None:
        return

    def _has_valid_bridge_token(self) -> bool:
        tok = self.headers.get("X-Bridge-Token", "")
        return bool(tok) and hmac.compare_digest(tok, STATE.token)

    def _has_valid_cookie(self) -> bool:
        raw = self.headers.get("Cookie", "")
        with STATE.lock:
            sessions = list(STATE.sessions)
        for part in raw.split(";"):
            k, _, v = part.strip().partition("=")
            if k == "zn_session":
                val = v.strip()
                if any(hmac.compare_digest(val, s) for s in sessions):
                    return True
        return False

    def _is_authorized(self) -> bool:
        # A web page open in a browser on this computer also reaches the server from the computer
        # itself, so the address it asked for must be ours too.
        host = re.sub(r":\d+$", "", self.headers.get("Host", "").lower())
        if self.client_address[0] in ("127.0.0.1", "::1") and (
            host in ("127.0.0.1", "localhost", "[::1]") or host.endswith(".local")
        ):
            return True
        return self._has_valid_bridge_token() or self._has_valid_cookie()

    def _pair_cookie_header(self, session_tok: str) -> str:
        return f"zn_session={session_tok}; HttpOnly; SameSite=Strict; Path=/; Max-Age=2592000"

    def _send_bytes(
        self,
        status: int,
        data: bytes,
        content_type: str,
        extra_headers: list[tuple[str, str]] | None = None,
    ) -> None:
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(data)))
        self.send_header(
            "Cache-Control",
            "no-store"
            if (
                content_type.startswith("application/json")
                or content_type.startswith("text/plain")
                or content_type == "application/octet-stream"
            )
            else "public, max-age=60",
        )
        if self._has_valid_bridge_token():
            self.send_header("X-Bridge-Token", STATE.token)
        for hk, hv in extra_headers or ():
            self.send_header(hk, hv)
        self.end_headers()
        self.wfile.write(data)

    def _send_json(
        self,
        status: int,
        obj: Any,
        extra_headers: list[tuple[str, str]] | None = None,
    ) -> None:
        self._send_bytes(
            status,
            json.dumps(obj, ensure_ascii=False).encode("utf-8"),
            "application/json; charset=utf-8",
            extra_headers=extra_headers,
        )

    def _send_text(
        self,
        status: int,
        text: str,
        extra_headers: list[tuple[str, str]] | None = None,
    ) -> None:
        hdrs = [("X-Content-Type-Options", "nosniff")]
        if extra_headers:
            hdrs.extend(extra_headers)
        self._send_bytes(
            status,
            text.encode("utf-8"),
            "text/plain; charset=utf-8",
            extra_headers=hdrs,
        )

    def _refuse(self, status: int, error: str) -> None:
        self.close_connection = True  # the rest of the request is not read
        self._send_json(status, {"error": error}, extra_headers=[("Connection", "close")])

    def _from_other_site(self) -> bool:
        origin = self.headers.get("Origin")
        if origin is None:
            return False
        return re.sub(r"^https?://", "", origin.lower()) != self.headers.get("Host", "").lower()

    def _read_body(self) -> bytes | None:
        """The request body, or None if it was refused (already answered)."""
        authorized = self._is_authorized()
        try:
            length = int(self.headers.get("Content-Length") or 0)
        except ValueError:
            length = -1
        if not 0 <= length <= (MAX_BODY if authorized else MAX_BODY_UNPAIRED):
            if authorized:
                self._refuse(413, "Upload is too large")
            else:
                self._refuse(401, "Unauthorized — pair this device first")
            return None
        body = self.rfile.read(length)
        if len(body) != length:  # the sender stopped halfway, for example when the game closes its save
            self._refuse(400, "Upload was cut off")
            return None
        return body

    def do_OPTIONS(self) -> None:
        self.send_response(204)
        self.send_header("Content-Length", "0")
        self.end_headers()

    def do_GET(self) -> None:
        parsed_url = urlparse(self.path)
        path = parsed_url.path
        if path == "/pair":
            qs = parse_qs(parsed_url.query)
            code = (qs.get("code") or [""])[0]
            session_tok = STATE.redeem_pair_code(code)
            if session_tok:
                self.send_response(302)
                self.send_header("Location", "/")
                self.send_header("Set-Cookie", self._pair_cookie_header(session_tok))
                self.send_header("Content-Length", "0")
                self.end_headers()
            else:
                self._send_json(401, {"error": "Invalid or expired pairing code"})
            return
        if path.startswith("/api/") and not self._is_authorized():
            self._send_json(401, {"error": "Unauthorized — pair this device first"})
            return
        if path == "/api/items":
            self._send_bytes(200, STATE.items_json_bytes, "application/json; charset=utf-8")
            return
        if path == "/api/actor-names":
            self._send_json(200, STATE.actor_names())
            return
        if path == "/api/mods":
            self._send_bytes(200, STATE.overlay_json_bytes, "application/json; charset=utf-8")
            return
        if path == "/api/state":
            self._send_json(200, STATE.get_state())
            return
        if path == "/api/choice":
            with STATE.lock:
                chosen = STATE.choice.json()
            self._send_json(200, chosen)
            return
        if path == "/api/live":
            with STATE.lock:
                live = dict(STATE.live)
                live["save_ts"] = STATE.last_sync.get("timestamp")
                live["sharing_rev"] = STATE.sharing_rev
                live["choice_rev"] = STATE.choice.rev
                live["voice_rev"] = STATE.voices.rev
                rem = STATE.switch_pair_expires - time.time()
                live["pair_window_sec"] = int(math.ceil(rem)) if rem > 0 else 0
            self._send_json(200, live)
            return
        if path == "/api/notes":
            with STATE.lock:
                notes = list(STATE.notes)
            self._send_json(200, notes)
            return
        if path == "/api/voices":
            self._send_json(200, STATE.voices.snapshot())
            return
        if path == "/api/voices/download-status":
            with STATE.voices.lock:
                st = dict(STATE.voices.download_state)
            self._send_json(200, st)
            return
        if path.startswith("/api/voices/audio/"):
            vid = path[len("/api/voices/audio/") :].strip("/")
            found = STATE.voices.ensure_audio_file(vid)
            if not found:
                self._send_json(404, {"error": "Audio not found"})
                return
            fpath, ctype = found
            self._send_audio_range(fpath, ctype)
            return
        if path.startswith("/api/voices/portrait/"):
            sp = path[len("/api/voices/portrait/") :].strip("/")
            found = STATE.voices.portrait_file(sp)
            if not found:
                self._send_json(404, {"error": "Portrait not found"})
                return
            fpath, ctype = found
            data = fpath.read_bytes()
            self.send_response(200)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Cache-Control", "no-cache")
            self.end_headers()
            self.wfile.write(data)
            return
        if path.startswith("/api/notes/") and path.endswith("/audio"):
            rid = path[len("/api/notes/") : -len("/audio")]
            with STATE.lock:
                note = next((n for n in STATE.notes if n.get("id") == rid and n.get("audio")), None)
            clip = NOTES_AUDIO_DIR / _safe_note_id(rid)
            if note is None or not clip.is_file():
                self._send_json(404, {"error": "Recording not found"})
            else:
                self._send_bytes(200, clip.read_bytes(), note["audio"])
            return
        if path == "/api/itembox":
            with STATE.lock:
                box = [_enrich_itembox_record(it) for it in STATE.itembox]
            self._send_json(200, box)
            return
        if path == "/api/autobuilds":
            with STATE.lock:
                builds = [dict(ab) for ab in STATE.autobuilds]
            self._send_json(200, builds)
            return
        if path == "/api/photos":
            with STATE.lock:
                photos = list(STATE.photos)
            self._send_json(200, photos)
            return
        if path.startswith("/api/photos/") and path.endswith("/image"):
            parts = path.strip("/").split("/")
            if len(parts) == 4:
                img = STATE.get_photo_image(parts[2])
                if img is None:
                    self._send_json(404, {"error": "Photo not found"})
                else:
                    raw_img, ctype = img
                    self._send_bytes(200, raw_img, ctype)
                return
        if path == "/api/live-flags":
            with STATE.lock:
                flags = dict(STATE.live_flags)
            self._send_json(200, flags)
            return
        if path == "/api/bridge/status":
            with STATE.lock:
                has_withdraw = any(bool(it.get("will_withdraw")) for it in STATE.itembox)
            self._send_text(200, "1\n" if has_withdraw else "0\n")
            return
        if path == "/api/bridge/itembox/withdraw":
            self._send_text(200, STATE.bridge_itembox_withdraw_tsv())
            return
        if path == "/api/bridge/combine/list":
            ids = STATE.bridge_combine_list_ids()
            self._send_text(200, ("\n".join(ids) + "\n") if ids else "")
            return
        if path.startswith("/api/bridge/combine/get/"):
            rid = path[len("/api/bridge/combine/get/") :].strip("/")
            blob = STATE.bridge_combine_get_blob(rid)
            if blob is None:
                self._send_json(404, {"error": "Blueprint not found"})
            else:
                self._send_bytes(
                    200,
                    blob,
                    "application/octet-stream",
                    extra_headers=[("X-Content-Type-Options", "nosniff")],
                )
            return
        if path.startswith("/api/autobuilds/") and path.endswith("/thumb"):
            parts = path.strip("/").split("/")
            if len(parts) == 4:
                th = STATE.get_autobuild_thumb(parts[2])
                if th is None:
                    self._send_json(404, {"error": "Thumbnail not found"})
                else:
                    raw_th, ctype = th
                    self._send_bytes(200, raw_th, ctype)
                return

        rel = "index.html" if path == "/" else path.lstrip("/")
        target = (PUBLIC_DIR / rel).resolve()
        if not target.is_relative_to(PUBLIC_DIR.resolve()) or not target.is_file():
            self._send_json(404, {"error": "Not found"})
            return
        ctype = (
            MIME_EXTRA.get(target.suffix.lower())
            or mimetypes.guess_type(str(target))[0]
            or "application/octet-stream"
        )
        self._send_bytes(200, target.read_bytes(), ctype)

    def _send_audio_range(self, fpath: Path, ctype: str) -> None:
        size = fpath.stat().st_size
        rng = self.headers.get("Range")
        start, end = 0, size - 1
        status = 200
        if rng and rng.startswith("bytes="):
            spec = rng[6:].split(",", 1)[0].strip()
            m = re.fullmatch(r"(\d*)-(\d*)", spec)
            if not m or (not m.group(1) and not m.group(2)):
                self.send_response(416)
                self.send_header("Content-Range", f"bytes */{size}")
                self.send_header("Content-Length", "0")
                self.end_headers()
                return
            if m.group(1):
                start = int(m.group(1))
                end = int(m.group(2)) if m.group(2) else size - 1
            else:
                suffix = int(m.group(2))
                start = max(0, size - suffix)
            if start >= size or end < start:
                self.send_response(416)
                self.send_header("Content-Range", f"bytes */{size}")
                self.send_header("Content-Length", "0")
                self.end_headers()
                return
            end = min(end, size - 1)
            status = 206
        length = max(0, end - start + 1)
        self.send_response(status)
        self.send_header("Content-Type", ctype)
        self.send_header("Accept-Ranges", "bytes")
        self.send_header("Cache-Control", "no-store")
        if status == 206:
            self.send_header("Content-Range", f"bytes {start}-{end}/{size}")
        self.send_header("Content-Length", str(length))
        self.end_headers()
        with fpath.open("rb") as f:
            f.seek(start)
            left = length
            while left > 0:
                chunk = f.read(min(65536, left))
                if not chunk:
                    break
                self.wfile.write(chunk)
                left -= len(chunk)

    def do_POST(self) -> None:
        if self._from_other_site():
            self._refuse(403, "Request from another site")
            return
        path = urlparse(self.path).path
        if path == "/api/voices/import":
            if not self._is_authorized():
                self._send_json(401, {"error": "Unauthorized — pair this device first"})
                return
            self._handle_voice_import()
            return
        body = self._read_body()
        if body is None:
            return
        try:
            self._post(path, body)
        except (ValueError, TypeError, AttributeError, OverflowError) as exc:
            self._refuse(400, f"Invalid request: {exc}")

    def _handle_voice_import(self) -> None:
        try:
            length = int(self.headers.get("Content-Length") or "0")
        except ValueError:
            self._send_json(400, {"error": "Invalid Content-Length"})
            return
        if length <= 0 or length > voices_mod.MAX_IMPORT_BYTES:
            self._send_json(413 if length > voices_mod.MAX_IMPORT_BYTES else 400, {"error": "Upload size out of range (max 512 MB)"})
            return
        filename = unquote(self.headers.get("X-Filename") or "pack.zip")
        STATE.voices.storage_dir.mkdir(parents=True, exist_ok=True)
        fd, tmp_name = tempfile.mkstemp(dir=str(STATE.voices.storage_dir), suffix=".upload.tmp")
        tmp_path = Path(tmp_name)
        try:
            with os.fdopen(fd, "wb") as out:
                left = length
                while left > 0:
                    chunk = self.rfile.read(min(65536, left))
                    if not chunk:
                        raise ValueError("Upload cut off")
                    out.write(chunk)
                    left -= len(chunk)
            res = STATE.voices.import_stream_file(filename, tmp_path)
            self._send_json(200, res)
        except Exception as exc:
            self._send_json(400, {"error": str(exc) or "Import failed"})
        finally:
            tmp_path.unlink(missing_ok=True)

    def _post(self, path: str, body: bytes) -> None:

        if path == "/api/pair":
            try:
                req = json.loads(body.decode("utf-8")) if body else {}
            except ValueError:
                req = {}
            code = str(req.get("code") or "")
            session_tok = STATE.redeem_pair_code(code)
            if session_tok:
                self._send_json(
                    200,
                    {"ok": True},
                    extra_headers=[("Set-Cookie", self._pair_cookie_header(session_tok))],
                )
            else:
                self._send_json(401, {"error": "Invalid or expired pairing code"})
            return

        if path.startswith("/api/") and not self._is_authorized():
            self._send_json(401, {"error": "Unauthorized — pair this device first"})
            return

        if path == "/api/bridge/pair-window":
            STATE.switch_pair_expires = time.time() + 60.0
            self._send_json(
                200,
                {"active": True, "expires_in": 60, "lan_ip": _lan_ip(), "udp_port": DEFAULT_UDP_PORT},
            )
            return

        if path == "/api/pair-code":
            self._send_json(200, STATE.create_pair_code())
            return

        if path == "/api/bridge/itembox/insert":
            count = STATE.bridge_itembox_insert_tsv(body.decode("utf-8", errors="replace"))
            self._send_text(200, f"OK {count}\n")
            return

        if path == "/api/bridge/itembox/ack":
            STATE.bridge_itembox_ack(body.decode("utf-8", errors="replace"))
            self._send_text(200, "OK\n")
            return

        if path == "/api/bridge/combine/create":
            try:
                rec = STATE.bridge_combine_create(body)
                self._send_text(200, f"OK {rec['id']}\n")
            except ValueError as exc:
                self._send_json(400, {"error": str(exc)})
            return

        if path == "/api/bridge/combine/ack":
            STATE.bridge_combine_ack(body.decode("utf-8", errors="replace"))
            self._send_text(200, "OK\n")
            return

        if path == "/api/bridge/photo/create":
            try:
                rec = STATE.bridge_photo_create(body)
                self._send_text(200, f"OK {rec['id']}\n")
            except ValueError as exc:
                self._send_json(400, {"error": str(exc)})
            return

        if path.startswith("/api/autobuilds/") and path.endswith("/toggle-receive"):
            parts = path.strip("/").split("/")
            if len(parts) == 4:
                updated = STATE.toggle_autobuild_receive(parts[2])
                if updated is not None:
                    self._send_json(200, updated)
                else:
                    self._send_json(404, {"error": "Autobuild not found"})
                return

        if path.startswith("/api/itembox/") and path.endswith("/toggle-withdraw"):
            parts = path.strip("/").split("/")
            if len(parts) == 4:
                updated = STATE.toggle_itembox_withdraw(parts[2])
                if updated is not None:
                    self._send_json(200, updated)
                else:
                    self._send_json(404, {"error": "Item not found"})
                return

        if path == "/api/upload":
            ctype = self.headers.get("Content-Type", "")
            filename = self.headers.get("X-Filename", "progress.sav")
            raw = body
            if "multipart/form-data" in ctype:
                parsed_mp = _parse_multipart_file(ctype, body)
                if not parsed_mp:
                    self._send_json(400, {"error": "No file found in multipart upload"})
                    return
                raw, filename = parsed_mp
            if not raw:
                self._send_json(400, {"error": "Empty upload"})
                return
            try:
                state = STATE.apply_save(raw, filename, "upload")
                self._send_json(200, state)
            except save_parser.SaveError as exc:
                self._send_json(400, {"error": str(exc)})
            return

        if path == "/api/sync-ftp":
            try:
                req = json.loads(body.decode("utf-8")) if body else {}
            except ValueError:
                req = {}
            host = str(req.get("host") or DEFAULT_FTP_HOST).strip()
            port = int(req.get("port") or DEFAULT_FTP_PORT)
            user = str(req.get("user") or "anonymous")
            password = str(req.get("password") or "anonymous")
            try:
                raw, filename = pull_totk_save_ftp(host, port, user, password)
                state = STATE.apply_save(raw, filename, "ftp")
                self._send_json(200, state)
            except (save_parser.SaveError, *ftplib.all_errors, OSError) as exc:
                self._send_json(502, {"error": f"Switch 2 FTP sync failed: {exc}"})
            return

        if path == "/api/choice":
            try:
                with STATE.lock:
                    if STATE.choice.change(json.loads(body.decode("utf-8"))):
                        _write_json_list(CHOICE_PATH, {**STATE.choice.json(), "v": 3})
                    chosen = STATE.choice.json()
                self._send_json(200, chosen)
            except (ValueError, TypeError, AttributeError):
                self._send_json(400, {"error": "Invalid choice"})
            return

        if path == "/api/voices/heard":
            try:
                req = json.loads(body.decode("utf-8")) if body else {}
                if req.get("reset"):
                    res = STATE.voices.set_heard(reset=True)
                else:
                    ids = req.get("ids") if isinstance(req.get("ids"), list) else ([str(req["id"])] if "id" in req else [])
                    res = STATE.voices.set_heard([str(x) for x in ids], bool(req.get("heard", True)))
                self._send_json(200, res)
            except (ValueError, TypeError):
                self._send_json(400, {"error": "Invalid voice heard payload"})
            return

        if path == "/api/voices/config":
            try:
                req = json.loads(body.decode("utf-8")) if body else {}
                self._send_json(200, STATE.voices.set_config(req))
            except (ValueError, TypeError) as exc:
                self._send_json(400, {"error": str(exc)})
            return

        if path == "/api/voices/download":
            try:
                req = json.loads(body.decode("utf-8")) if body else {}
                url_ov = str(req["url"]) if "url" in req and req["url"] is not None else None
                self._send_json(200, STATE.voices.start_download(url_ov))
            except (ValueError, TypeError) as exc:
                self._send_json(400, {"error": str(exc)})
            return

        if path == "/api/live":
            try:
                payload = json.loads(body.decode("utf-8")) if body else {}
                live = STATE.update_live(payload, from_udp=False)
                self._send_json(200, live)
            except (ValueError, TypeError) as exc:
                self._send_json(400, {"error": f"Invalid telemetry payload: {exc}"})
            return

        if path == "/api/autobuilds/import-hyruleworks":
            try:
                payload = json.loads(body.decode("utf-8")) if body else {}
                rec = STATE.import_hyruleworks(str(payload.get("url") or ""))
                self._send_json(200, rec)
            except Exception as exc:
                self._send_json(400, {"error": str(exc) or "Import failed"})
            return

        if path in ("/api/notes", "/api/itembox", "/api/autobuilds"):
            try:
                payload = json.loads(body.decode("utf-8")) if body else {}
            except ValueError as exc:
                self._send_json(400, {"error": f"Invalid JSON: {exc}"})
                return
            now_iso = datetime.now(timezone.utc).isoformat()
            rid = str(payload.get("id") or "")
            if not re.fullmatch(r"[A-Za-z0-9_-]{1,32}", rid):
                rid = uuid.uuid4().hex[:12]

            if path == "/api/notes":
                rec = {
                    "id": rid,
                    "title": str(payload.get("title") or "Map Note").strip()[:80],
                    "body": str(payload.get("body") or "").strip()[:500],
                    "tag": str(payload.get("tag") or "Reminder").strip()[:32],
                    "x": round(_finite(payload.get("x", 0.0)), 2),
                    "y": round(_finite(payload.get("y", 150.0)), 2),
                    "z": round(_finite(payload.get("z", 0.0)), 2),
                    "layer": payload.get("layer") if payload.get("layer") in ("sky", "surface", "depths") else "surface",
                    "created_at": now_iso,
                }
                if payload.get("stamp"):  # the in-game stamp these details belong to
                    rec["stamp"] = str(payload["stamp"])[:64]
                if payload.get("audio"):
                    ctype = str(payload.get("audio_type") or "").split(";")[0].strip().lower()
                    try:
                        clip = base64.b64decode(str(payload["audio"]), validate=True)
                    except ValueError:
                        clip = b""
                    if ctype not in NOTE_AUDIO_TYPES or not clip or len(clip) > NOTE_AUDIO_MAX:
                        self._send_json(400, {"error": "Unsupported voice recording"})
                        return
                    rec["id"] = uuid.uuid4().hex[:12]
                    NOTES_AUDIO_DIR.mkdir(parents=True, exist_ok=True)
                    (NOTES_AUDIO_DIR / rec["id"]).write_bytes(clip)
                    rec["audio"] = ctype
                    rec["audio_ms"] = max(0, int(payload.get("audio_ms") or 0))
                self._send_json(200, STATE._add_record("notes", NOTES_PATH, rec))
                return

            if path == "/api/itembox":
                name_val = str(payload.get("name") or payload.get("item_id") or "Item").strip()[:80]
                item_id_val = _sanitize_tsv_field(payload.get("item_id") or name_val, 63)
                attached_val = _sanitize_tsv_field(payload.get("attached_id") or "", 63)
                ex_type_val = _sanitize_tsv_field(payload.get("ex_effect_type") or "", 63)
                rec = {
                    "id": rid,
                    "item_id": item_id_val,
                    "name": name_val,
                    "category": str(payload.get("category") or _infer_item_category(item_id_val)).strip()[:32],
                    "qty": max(1, int(payload.get("qty", 1))),
                    "attached_id": attached_val,
                    "cur_durability": int(payload.get("cur_durability", -1)),
                    "max_durability": int(payload.get("max_durability", -1)),
                    "ex_effect_type": ex_type_val,
                    "ex_effect_value": int(payload.get("ex_effect_value", 0)),
                    "record_extra_life": int(payload.get("record_extra_life", 0)),
                    "has_record_extra_life": bool(payload.get("has_record_extra_life", False)),
                    "bonus": str(payload.get("bonus") or "").strip()[:80],
                    "will_withdraw": bool(payload.get("will_withdraw", False)),
                    "source": str(payload.get("source") or "web").strip()[:16],
                    "created_at": now_iso,
                }
                self._send_json(200, STATE._add_record("itembox", ITEMBOX_PATH, rec))
                return

            if path == "/api/autobuilds":
                rec = {
                    "id": rid,
                    "name": str(payload.get("name") or "Zonai Build").strip()[:80],
                    "parts": str(payload.get("parts") or "").strip()[:300],
                    "cost": max(0, int(payload.get("cost", 0))),
                    "notes": str(payload.get("notes") or "").strip()[:400],
                    "created_at": now_iso,
                }
                self._send_json(200, STATE._add_record("autobuilds", AUTOBUILDS_PATH, rec))
                return

        self._send_json(404, {"error": "Unknown API endpoint"})

    def do_DELETE(self) -> None:
        if self._from_other_site():
            self._refuse(403, "Request from another site")
            return
        path = urlparse(self.path).path
        if path.startswith("/api/") and not self._is_authorized():
            self._send_json(401, {"error": "Unauthorized — pair this device first"})
            return
        if path == "/api/voices/download":
            self._send_json(200, STATE.voices.cancel_download())
            return
        if path == "/api/voices/pack":
            self._send_json(200, STATE.voices.remove_pack())
            return
        for prefix, attr, fpath in (
            ("/api/notes/", "notes", NOTES_PATH),
            ("/api/itembox/", "itembox", ITEMBOX_PATH),
            ("/api/autobuilds/", "autobuilds", AUTOBUILDS_PATH),
            ("/api/photos/", "photos", PHOTOS_PATH),
        ):
            if path.startswith(prefix):
                rid = path[len(prefix) :].strip("/")
                if rid and STATE._delete_record(attr, fpath, rid):
                    if attr == "autobuilds":
                        STATE.delete_autobuild_files(rid)
                    elif attr == "photos":
                        STATE.delete_photo_files(rid)
                    elif attr == "notes":
                        (NOTES_AUDIO_DIR / _safe_note_id(rid)).unlink(missing_ok=True)
                    self._send_json(200, {"deleted": rid})
                else:
                    self._send_json(404, {"error": "Not found"})
                return
        self._send_json(404, {"error": "Unknown API endpoint"})


def main() -> None:
    udp_thread = threading.Thread(target=udp_listener, args=(DEFAULT_UDP_PORT,), daemon=True)
    udp_thread.start()

    server = ThreadingHTTPServer(("0.0.0.0", DEFAULT_PORT), NotesHandler)
    lan = _lan_ip()
    print(f"Link Notes Server running ({len(STATE.items)} tracked TOTK items):")
    print(f"  Local UI    : http://localhost:{DEFAULT_PORT}")
    print(f"  Phone / LAN : http://{lan}:{DEFAULT_PORT}")
    print(f"  Bridge auth : stored in {AUTH_PATH}")
    print(f"  UDP Bridge  : 0.0.0.0:{DEFAULT_UDP_PORT}")
    print(f"  Switch2 FTP : {DEFAULT_FTP_HOST}:{DEFAULT_FTP_PORT} (read-only)")
    print("  SD:/kaihen/config/link-notes.ini:")
    print(f"    host={lan}")
    print(f"    port={DEFAULT_UDP_PORT}")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nShutting down.")
        server.server_close()


if __name__ == "__main__":
    main()
