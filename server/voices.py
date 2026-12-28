"""Voice Memories state, sync protocol, pack importer, and offline downloader.

Zero copyrighted media or URLs live here — users import their own local .zip /
audio files or configure their own HTTP/HTTPS pack URL.
"""
from __future__ import annotations

import json
import os
import re
import shutil
import struct
import tempfile
import threading
import urllib.error
import urllib.request
import zipfile
import zlib
from pathlib import Path
from typing import Any
from urllib.parse import quote, urljoin

MAX_VOICES = 256
VOICE_WORDS = MAX_VOICES // 32
U32_MAX = 0xFFFFFFFF
MAX_ENTRY_BYTES = 25 * 1024 * 1024
MAX_PORTRAIT_BYTES = 2 * 1024 * 1024
MAX_IMPORT_BYTES = 512 * 1024 * 1024
DEFAULT_PATTERN = "{id}.mp3"

AUDIO_EXTS = {
    ".mp3": "audio/mpeg",
    ".opus": "audio/ogg",
    ".ogg": "audio/ogg",
    ".m4a": "audio/mp4",
    ".wav": "audio/wav",
    ".webm": "audio/webm",
}

PORTRAIT_EXTS = {
    ".png": "image/png",
    ".jpg": "image/jpeg",
    ".jpeg": "image/jpeg",
    ".webp": "image/webp",
}

PORTRAIT_SPEAKER_ALIAS = {
    "rauru": "rauru",
    "zelda": "zelda",
    "princess_zelda": "zelda",
    "princess zelda": "zelda",
    "kohga": "kohga",
    "master_kohga": "kohga",
    "master kohga": "kohga",
}

SPEAKER_PREFIX = {
    "Rauru": "rauru",
    "Zelda": "zelda",
    "Master Kohga": "kohga",
}
SPEAKER_MAX = {"rauru": 35, "zelda": 150, "kohga": 55}
FOLDER_ALIAS = {
    "rauru": "rauru",
    "sky": "rauru",
    "zelda": "zelda",
    "princess_zelda": "zelda",
    "princess zelda": "zelda",
    "surface": "zelda",
    "kohga": "kohga",
    "master_kohga": "kohga",
    "master kohga": "kohga",
    "depths": "kohga",
}

CANON_RE = re.compile(r"(?:^|[^a-z])(rauru|zelda|kohga)[_-]?(\d{1,3})(?:[^0-9]|$)")
NUM_RE = re.compile(r"(\d{1,3})")


def _norm_rel(path: str) -> str:
    return path.replace("\\", "/").lstrip("./").strip("/")


def _is_safe_rel(path: str) -> bool:
    norm = path.replace("\\", "/")
    if norm.startswith("/") or "\x00" in norm:
        return False
    parts = norm.split("/")
    return all(p not in ("..", "") or idx == len(parts) - 1 for idx, p in enumerate(parts))


def _canonical_from_speaker(prefix: str, num: int) -> str | None:
    top = SPEAKER_MAX.get(prefix)
    if top is None or not 1 <= num <= top:
        return None
    return f"{prefix}_{num:03d}"


def _canonical_from_seq(num: int) -> str | None:
    if 1 <= num <= 35:
        return f"rauru_{num:03d}"
    if 36 <= num <= 185:
        return f"zelda_{num - 35:03d}"
    if 186 <= num <= 240:
        return f"kohga_{num - 185:03d}"
    return None


def resolve_voice_id(rel_path: str, valid_ids: set[str], manifest_rev: dict[str, str] | None = None) -> tuple[str | None, str | None]:
    """Return (voice_id, ext) for an audio path, or (None, None)."""
    norm = _norm_rel(rel_path)
    if not norm or "__MACOSX/" in norm:
        return None, None
    name = norm.rsplit("/", 1)[-1]
    if name.startswith(".") or "." not in name:
        return None, None
    stem, ext = name.rsplit(".", 1)
    ext = "." + ext.lower()
    if ext not in AUDIO_EXTS:
        return None, None

    if manifest_rev:
        mapped = manifest_rev.get(norm.lower()) or manifest_rev.get(name.lower())
        if mapped and mapped in valid_ids:
            return mapped, ext

    low_stem = stem.lower()
    cm = CANON_RE.search(low_stem)
    if cm:
        vid = _canonical_from_speaker(cm.group(1), int(cm.group(2)))
        if vid and vid in valid_ids:
            return vid, ext

    if "/" in norm:
        folders = norm.lower().split("/")[:-1]
        for folder in reversed(folders):
            sp = FOLDER_ALIAS.get(folder)
            if sp:
                nm = NUM_RE.search(low_stem)
                if nm:
                    vid = _canonical_from_speaker(sp, int(nm.group(1)))
                    if vid and vid in valid_ids:
                        return vid, ext
                break

    if re.fullmatch(r"\d{1,3}", low_stem):
        vid = _canonical_from_seq(int(low_stem))
        if vid and vid in valid_ids:
            return vid, ext

    return None, None


def format_pattern(pattern: str, voice: dict[str, Any]) -> str:
    pat = (pattern or DEFAULT_PATTERN).strip() or DEFAULT_PATTERN
    sp = SPEAKER_PREFIX.get(voice["speaker"], "rauru")
    num = int(voice["num"])
    idx1 = int(voice["index"]) + 1
    out = (
        pat.replace("{id}", str(voice["id"]))
        .replace("{speaker}", sp)
        .replace("{num3}", f"{num:03d}")
        .replace("{num}", str(num))
        .replace("{index1_3}", f"{idx1:03d}")
        .replace("{index1}", str(idx1))
    )
    return out


def validate_base_url(url: str) -> str:
    u = (url or "").strip()
    if not u:
        return ""
    if not re.match(r"^https?://", u, re.I):
        raise ValueError("URL must start with http:// or https://")
    return u


def _atomic_write_bytes(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(path.suffix + ".tmp")
    tmp.write_bytes(data)
    os.replace(tmp, path)


def _atomic_write_json(path: Path, obj: Any) -> None:
    _atomic_write_bytes(path, json.dumps(obj, ensure_ascii=False, separators=(",", ":")).encode("utf-8"))


def resolve_portrait_speaker(rel_path: str, manifest_portraits_rev: dict[str, str] | None = None) -> tuple[str | None, str | None]:
    """Return (speaker_key, ext) for a speaker portrait image, or (None, None)."""
    norm = _norm_rel(rel_path)
    if not norm or "__MACOSX/" in norm:
        return None, None
    name = norm.rsplit("/", 1)[-1]
    if name.startswith(".") or "." not in name:
        return None, None
    stem, ext = name.rsplit(".", 1)
    ext = "." + ext.lower()
    if ext not in PORTRAIT_EXTS:
        return None, None

    if manifest_portraits_rev:
        mapped = manifest_portraits_rev.get(norm.lower()) or manifest_portraits_rev.get(name.lower())
        if mapped in SPEAKER_MAX:
            return mapped, ext

    sp = PORTRAIT_SPEAKER_ALIAS.get(stem.lower().strip())
    if sp:
        if "/" not in norm:
            return sp, ext
        folders = norm.lower().split("/")[:-1]
        if any(f in ("portraits", "portrait", "avatars", "speakers") for f in folders):
            return sp, ext
    return None, None


class VoiceManager:
    def __init__(self, voices_path: Path, storage_dir: Path) -> None:
        self.lock = threading.Lock()
        self.voices: list[dict[str, Any]] = json.loads(voices_path.read_text(encoding="utf-8")) if voices_path.is_file() else []
        self.by_id: dict[str, dict[str, Any]] = {v["id"]: v for v in self.voices}
        self.valid_ids: set[str] = set(self.by_id)
        self.storage_dir = storage_dir
        self.audio_dir = storage_dir / "audio"
        self.portraits_dir = storage_dir / "portraits"
        self.state_path = storage_dir / "voices_state.json"
        self.pack_path = storage_dir / "pack.json"
        self.remote_index_path = storage_dir / "remote_index.json"
        self.audio_dir.mkdir(parents=True, exist_ok=True)
        self.portraits_dir.mkdir(parents=True, exist_ok=True)

        self.remote_index: dict[str, Any] = {"mode": "", "url": "", "zip_size": 0, "entries": {}}
        self._fetch_locks: dict[str, threading.Lock] = {}
        self._fetch_locks_guard = threading.Lock()

        self.rev = 0
        self.heard = [0] * VOICE_WORDS
        self.answered = 0.0
        self.config: dict[str, Any] = {
            "base_url": "",
            "pattern": DEFAULT_PATTERN,
            "auto_play": True,
            "replay_heard": False,
        }
        self.pack_meta: dict[str, Any] = {"name": "", "lang": "", "captions": {}}
        self.download_state: dict[str, Any] = {
            "running": False,
            "phase": "idle",
            "done": 0,
            "total": 0,
            "downloaded": 0,
            "skipped": 0,
            "failed": 0,
            "bytes_done": 0,
            "bytes_total": 0,
            "error": "",
        }
        self._cancel_event = threading.Event()
        self._load()

    def _load(self) -> None:
        if self.state_path.is_file():
            try:
                raw = json.loads(self.state_path.read_text(encoding="utf-8"))
                if isinstance(raw, dict):
                    rev = int(raw.get("rev", 0))
                    hh = str(raw.get("heard_hex", ""))
                    if 0 <= rev <= U32_MAX and re.fullmatch(r"[0-9a-f]{64}", hh):
                        self.rev = rev
                        self.heard = [int(hh[i * 8 : (i + 1) * 8], 16) for i in range(VOICE_WORDS)]
                    self.config["base_url"] = str(raw.get("base_url") or "")
                    self.config["pattern"] = str(raw.get("pattern") or DEFAULT_PATTERN)
                    self.config["auto_play"] = bool(raw.get("auto_play", True))
                    self.config["replay_heard"] = bool(raw.get("replay_heard", False))
            except (ValueError, OSError):
                pass
        if self.pack_path.is_file():
            try:
                pm = json.loads(self.pack_path.read_text(encoding="utf-8"))
                if isinstance(pm, dict):
                    self.pack_meta["name"] = str(pm.get("name") or "")
                    self.pack_meta["lang"] = str(pm.get("lang") or "")
                    caps = pm.get("captions")
                    if isinstance(caps, dict):
                        self.pack_meta["captions"] = {
                            str(k): str(v) for k, v in caps.items() if k in self.valid_ids and isinstance(v, str)
                        }
            except (ValueError, OSError):
                pass
        if self.remote_index_path.is_file():
            try:
                ri = json.loads(self.remote_index_path.read_text(encoding="utf-8"))
                if isinstance(ri, dict) and isinstance(ri.get("entries"), dict):
                    self.remote_index = {
                        "mode": str(ri.get("mode") or ""),
                        "url": str(ri.get("url") or ""),
                        "zip_size": int(ri.get("zip_size") or 0),
                        "entries": dict(ri["entries"]),
                    }
            except (ValueError, OSError):
                pass

    def _save_remote_index_locked(self) -> None:
        _atomic_write_json(self.remote_index_path, self.remote_index)

    def _get_fetch_lock(self, vid: str) -> threading.Lock:
        with self._fetch_locks_guard:
            lk = self._fetch_locks.get(vid)
            if lk is None:
                lk = threading.Lock()
                self._fetch_locks[vid] = lk
            return lk

    def _save_state_locked(self) -> None:
        _atomic_write_json(self.state_path, {
            "rev": self.rev,
            "heard_hex": self._heard_hex_locked(),
            **self.config,
        })

    def _save_pack_locked(self) -> None:
        _atomic_write_json(self.pack_path, self.pack_meta)

    def _heard_hex_locked(self) -> str:
        return "".join(f"{w:08x}" for w in self.heard)

    def _heard_ids_locked(self) -> list[str]:
        return [
            v["id"]
            for v in self.voices
            if (self.heard[v["index"] // 32] >> (v["index"] % 32)) & 1
        ]

    def local_files(self) -> dict[str, str]:
        out: dict[str, str] = {}
        if not self.audio_dir.is_dir():
            return out
        for p in self.audio_dir.iterdir():
            if not p.is_file():
                continue
            ext = p.suffix.lower()
            if ext in AUDIO_EXTS and p.stem in self.valid_ids:
                out[p.stem] = ext
        return out

    def audio_file(self, vid: str) -> tuple[Path, str] | None:
        if vid not in self.valid_ids:
            return None
        for ext, ctype in AUDIO_EXTS.items():
            p = self.audio_dir / f"{vid}{ext}"
            if p.is_file():
                return p, ctype
        return None

    def _store_audio_file(self, vid: str, ext: str, src_path: Path) -> None:
        # Remove any previous extension for this id before moving new file in.
        for old_ext in AUDIO_EXTS:
            if old_ext != ext:
                (self.audio_dir / f"{vid}{old_ext}").unlink(missing_ok=True)
        dest = self.audio_dir / f"{vid}{ext}"
        self.audio_dir.mkdir(parents=True, exist_ok=True)
        os.replace(src_path, dest)

    def portraits_available(self) -> list[str]:
        found: list[str] = []
        for sp in ("rauru", "zelda", "kohga"):
            if self.portrait_file(sp) is not None:
                found.append(sp)
        return found

    def portrait_file(self, speaker: str) -> tuple[Path, str] | None:
        sp = PORTRAIT_SPEAKER_ALIAS.get((speaker or "").strip().lower())
        if not sp:
            return None
        for ext, ctype in PORTRAIT_EXTS.items():
            p = self.portraits_dir / f"{sp}{ext}"
            if p.is_file():
                return p, ctype
        return None

    def _store_portrait_file(self, speaker: str, ext: str, src_path: Path) -> None:
        for old_ext in PORTRAIT_EXTS:
            if old_ext != ext:
                (self.portraits_dir / f"{speaker}{old_ext}").unlink(missing_ok=True)
        dest = self.portraits_dir / f"{speaker}{ext}"
        self.portraits_dir.mkdir(parents=True, exist_ok=True)
        os.replace(src_path, dest)

    def set_heard(self, ids: list[str] | None = None, val: bool = True, reset: bool = False) -> dict[str, Any]:
        with self.lock:
            before = list(self.heard)
            if reset:
                self.heard = [0] * VOICE_WORDS
            elif ids:
                for vid in ids:
                    v = self.by_id.get(vid)
                    if not v:
                        continue
                    idx = v["index"]
                    if val:
                        self.heard[idx // 32] |= 1 << (idx % 32)
                    else:
                        self.heard[idx // 32] &= ~(1 << (idx % 32))
            if self.heard != before:
                self.rev += 1 if self.rev % 2 else 2
                self._save_state_locked()
            return {"rev": self.rev, "heard": self._heard_ids_locked()}

    def take(self, o: dict[str, Any]) -> bool:
        try:
            rev = int(o.get("rev", 0))
            hh = str(o.get("heard", ""))
        except (ValueError, TypeError):
            return False
        if not re.fullmatch(r"[0-9a-f]{64}", hh):
            return False
        with self.lock:
            if rev <= self.rev or rev > U32_MAX:
                return False
            self.heard = [int(hh[i * 8 : (i + 1) * 8], 16) for i in range(VOICE_WORDS)]
            self.rev = rev
            self._save_state_locked()
            return True

    def answer(self, theirs: int, token: str, now: float) -> str | None:
        with self.lock:
            if theirs == self.rev or 0 <= now - self.answered < 1.0:
                return None
            self.answered = now
            if theirs > self.rev:
                return f"LNVWANT\ntoken={token}\n"
            return f"LNVOICE\ntoken={token}\nrev={self.rev:x}\nheard={self._heard_hex_locked()}\n"

    def set_config(self, o: dict[str, Any]) -> dict[str, Any]:
        need_index = False
        url = ""
        pattern = DEFAULT_PATTERN
        with self.lock:
            if "base_url" in o:
                new_url = validate_base_url(str(o["base_url"] or ""))
                if new_url != self.config["base_url"] or o.get("reindex"):
                    need_index = True
                self.config["base_url"] = new_url
            if "pattern" in o:
                pat = str(o["pattern"] or "").strip() or DEFAULT_PATTERN
                if pat != self.config["pattern"]:
                    need_index = True
                self.config["pattern"] = pat
            if "auto_play" in o:
                self.config["auto_play"] = bool(o["auto_play"])
            if "replay_heard" in o:
                self.config["replay_heard"] = bool(o["replay_heard"])
            self._save_state_locked()
            url = self.config["base_url"]
            pattern = self.config["pattern"]
            out = dict(self.config)
        if need_index:
            idx_res = self.index_remote_url(url, pattern)
            out.update(idx_res)
        else:
            with self.lock:
                out["remote_mode"] = self.remote_index.get("mode", "")
                out["remote_count"] = len(self.remote_index.get("entries", {}))
        return out

    def snapshot(self) -> dict[str, Any]:
        local = self.local_files()
        portraits = self.portraits_available()
        with self.lock:
            remote_ids = sorted(self.remote_index.get("entries", {}).keys())
            remote_mode = str(self.remote_index.get("mode") or "")
            return {
                "voices": self.voices,
                "rev": self.rev,
                "heard": self._heard_ids_locked(),
                "local": local,
                "remote": remote_ids,
                "remote_mode": remote_mode,
                "portraits": portraits,
                "captions": dict(self.pack_meta["captions"]),
                "pack": {
                    "name": self.pack_meta["name"],
                    "lang": self.pack_meta["lang"],
                    **self.config,
                },
                "download": dict(self.download_state),
            }

    @staticmethod
    def _parse_zip_cd(cd_bytes: bytes) -> list[dict[str, Any]]:
        entries: list[dict[str, Any]] = []
        pos = 0
        end = len(cd_bytes)
        while pos + 46 <= end:
            sig = cd_bytes[pos : pos + 4]
            if sig != b"PK\x01\x02":
                break
            method = struct.unpack_from("<H", cd_bytes, pos + 10)[0]
            csize = struct.unpack_from("<I", cd_bytes, pos + 20)[0]
            usize = struct.unpack_from("<I", cd_bytes, pos + 24)[0]
            nlen = struct.unpack_from("<H", cd_bytes, pos + 28)[0]
            elen = struct.unpack_from("<H", cd_bytes, pos + 30)[0]
            clen = struct.unpack_from("<H", cd_bytes, pos + 32)[0]
            lhoff = struct.unpack_from("<I", cd_bytes, pos + 42)[0]
            if pos + 46 + nlen + elen + clen > end:
                break
            raw_name = cd_bytes[pos + 46 : pos + 46 + nlen]
            name = raw_name.decode("utf-8", errors="replace")
            entries.append({
                "name": name,
                "method": method,
                "csize": csize,
                "usize": usize,
                "nlen": nlen,
                "off": lhoff,
            })
            pos += 46 + nlen + elen + clen
        return entries

    @staticmethod
    def _fetch_remote_zip_entry(url: str, zip_size: int, entry: dict[str, Any], max_bytes: int) -> bytes:
        off = int(entry["off"])
        csize = int(entry["csize"])
        nlen = int(entry["nlen"])
        method = int(entry["method"])
        if csize <= 0 or csize > max_bytes:
            raise ValueError("entry size out of range")
        # Fetch local header + up to 512 B extra + compressed payload in one Range call
        end_byte = min(zip_size - 1, off + 30 + nlen + 512 + csize - 1)
        headers = {"User-Agent": "LinkNotes/1.6", "Range": f"bytes={off}-{end_byte}"}
        req = urllib.request.Request(url, headers=headers)
        with urllib.request.urlopen(req, timeout=25) as resp:
            if resp.status != 206:
                raise ValueError(f"Expected 206, got {resp.status}")
            buf = resp.read()
        if len(buf) < 30 or buf[:4] != b"PK\x03\x04":
            raise ValueError("Invalid local zip header")
        lnlen = struct.unpack_from("<H", buf, 26)[0]
        lelen = struct.unpack_from("<H", buf, 28)[0]
        data_start = 30 + lnlen + lelen
        if data_start + csize <= len(buf):
            comp = buf[data_start : data_start + csize]
        else:
            d0 = off + data_start
            d1 = min(zip_size - 1, d0 + csize - 1)
            dreq = urllib.request.Request(url, headers={"User-Agent": "LinkNotes/1.6", "Range": f"bytes={d0}-{d1}"})
            with urllib.request.urlopen(dreq, timeout=25) as dresp:
                if dresp.status != 206:
                    raise ValueError(f"Expected 206, got {dresp.status}")
                comp = dresp.read()
        if len(comp) < csize:
            raise ValueError("Truncated zip entry")
        if method == 0:
            raw = comp
        elif method == 8:
            raw = zlib.decompress(comp, -15, max_bytes + 1)
            if len(raw) > max_bytes:
                raise ValueError("Decompressed entry exceeds limit")
        else:
            raise ValueError(f"Unsupported zip method {method}")
        return raw

    def index_remote_url(self, url: str, pattern: str = DEFAULT_PATTERN) -> dict[str, Any]:
        """Index a remote pack URL for on-demand streaming (ZIP Range CD or manifest/folder)."""
        if not url:
            with self.lock:
                self.remote_index = {"mode": "", "url": "", "zip_size": 0, "entries": {}}
                self.remote_index_path.unlink(missing_ok=True)
            return {"remote_mode": "", "remote_count": 0}

        headers = {"User-Agent": "LinkNotes/1.6"}
        low_path = url.split("?", 1)[0].lower()

        # 1) Try HTTP Range tail probe to index a remote .zip without downloading it
        if not low_path.endswith(".json"):
            try:
                rreq = urllib.request.Request(url, headers={**headers, "Range": "bytes=-65536"})
                with urllib.request.urlopen(rreq, timeout=15) as resp:
                    status = resp.status
                    final_url = resp.geturl()
                    ctype = (resp.headers.get("Content-Type") or "").lower()
                    cdisp = (resp.headers.get("Content-Disposition") or "").lower()
                    cr = resp.headers.get("Content-Range") or ""
                    if status == 206 and "/" in cr:
                        total_s = cr.rsplit("/", 1)[-1].strip()
                        if total_s.isdigit():
                            zip_size = int(total_s)
                            tail = resp.read(65536 + 1024)
                            eocd_pos = tail.rfind(b"PK\x05\x06")
                            if eocd_pos >= 0 and eocd_pos + 22 <= len(tail):
                                cd_size = struct.unpack_from("<I", tail, eocd_pos + 12)[0]
                                cd_off = struct.unpack_from("<I", tail, eocd_pos + 16)[0]
                                # Non-ZIP64 only
                                if cd_size != 0xFFFFFFFF and cd_off != 0xFFFFFFFF and 0 < cd_size <= 8 * 1024 * 1024:
                                    tail_start = max(0, zip_size - len(tail))
                                    if cd_off >= tail_start and (cd_off - tail_start + cd_size) <= len(tail):
                                        cd_bytes = tail[cd_off - tail_start : cd_off - tail_start + cd_size]
                                    else:
                                        cd_req = urllib.request.Request(
                                            final_url,
                                            headers={**headers, "Range": f"bytes={cd_off}-{cd_off + cd_size - 1}"},
                                        )
                                        with urllib.request.urlopen(cd_req, timeout=20) as cd_resp:
                                            if cd_resp.status != 206:
                                                raise ValueError("CD range failed")
                                            cd_bytes = cd_resp.read(cd_size)
                                    raw_entries = self._parse_zip_cd(cd_bytes)
                                    if raw_entries:
                                        manifest_rev: dict[str, str] = {}
                                        manifest_ports_rev: dict[str, str] = {}
                                        new_caps: dict[str, str] = {}
                                        pack_name = ""
                                        pack_lang = ""

                                        # Fetch manifest.json / captions.json first
                                        for e in raw_entries:
                                            norm = _norm_rel(e["name"])
                                            if "__MACOSX/" in norm or not _is_safe_rel(e["name"]):
                                                continue
                                            base = norm.rsplit("/", 1)[-1].lower()
                                            if base == "manifest.json" and e["csize"] <= 2 * 1024 * 1024:
                                                try:
                                                    m = json.loads(self._fetch_remote_zip_entry(final_url, zip_size, e, 2 * 1024 * 1024).decode("utf-8"))
                                                    if isinstance(m, dict):
                                                        pack_name = str(m.get("name") or pack_name)
                                                        pack_lang = str(m.get("lang") or pack_lang)
                                                        if isinstance(m.get("files"), dict):
                                                            for vid, rel in m["files"].items():
                                                                if vid in self.valid_ids and isinstance(rel, str):
                                                                    rn = _norm_rel(rel).lower()
                                                                    manifest_rev[rn] = vid
                                                                    manifest_rev[rn.rsplit("/", 1)[-1]] = vid
                                                        if isinstance(m.get("captions"), dict):
                                                            for vid, txt in m["captions"].items():
                                                                if vid in self.valid_ids and isinstance(txt, str):
                                                                    new_caps[vid] = txt
                                                        if isinstance(m.get("portraits"), dict):
                                                            for sp_k, rel in m["portraits"].items():
                                                                csp = PORTRAIT_SPEAKER_ALIAS.get(str(sp_k).strip().lower())
                                                                if csp and isinstance(rel, str):
                                                                    rn = _norm_rel(rel).lower()
                                                                    manifest_ports_rev[rn] = csp
                                                                    manifest_ports_rev[rn.rsplit("/", 1)[-1]] = csp
                                                except Exception:
                                                    pass
                                            elif base == "captions.json" and e["csize"] <= 2 * 1024 * 1024:
                                                try:
                                                    c = json.loads(self._fetch_remote_zip_entry(final_url, zip_size, e, 2 * 1024 * 1024).decode("utf-8"))
                                                    if isinstance(c, dict):
                                                        for vid, txt in c.items():
                                                            if vid in self.valid_ids and isinstance(txt, str):
                                                                new_caps[vid] = txt
                                                except Exception:
                                                    pass

                                        # Fetch optional portraits and index all audio entries
                                        indexed: dict[str, Any] = {}
                                        for e in raw_entries:
                                            if e["name"].endswith("/") or not _is_safe_rel(e["name"]):
                                                continue
                                            norm = _norm_rel(e["name"])
                                            base = norm.rsplit("/", 1)[-1].lower()
                                            if base in ("manifest.json", "captions.json") or "__MACOSX/" in norm:
                                                continue
                                            sp, pext = resolve_portrait_speaker(e["name"], manifest_ports_rev)
                                            if sp and pext and e["csize"] <= MAX_PORTRAIT_BYTES:
                                                try:
                                                    pdata = self._fetch_remote_zip_entry(final_url, zip_size, e, MAX_PORTRAIT_BYTES)
                                                    if pdata:
                                                        fd, tname = tempfile.mkstemp(dir=str(self.portraits_dir), suffix=pext + ".tmp")
                                                        with os.fdopen(fd, "wb") as out:
                                                            out.write(pdata)
                                                        self._store_portrait_file(sp, pext, Path(tname))
                                                except Exception:
                                                    pass
                                                continue
                                            vid, ext = resolve_voice_id(e["name"], self.valid_ids, manifest_rev)
                                            if vid and ext and e["method"] in (0, 8) and 0 < e["csize"] <= MAX_ENTRY_BYTES:
                                                indexed[vid] = {
                                                    "type": "zip",
                                                    "off": e["off"],
                                                    "csize": e["csize"],
                                                    "usize": e["usize"],
                                                    "method": e["method"],
                                                    "nlen": e["nlen"],
                                                    "ext": ext,
                                                }
                                        if indexed:
                                            with self.lock:
                                                if pack_name:
                                                    self.pack_meta["name"] = pack_name
                                                if pack_lang:
                                                    self.pack_meta["lang"] = pack_lang
                                                if new_caps:
                                                    self.pack_meta["captions"].update(new_caps)
                                                if pack_name or pack_lang or new_caps:
                                                    self._save_pack_locked()
                                                self.remote_index = {
                                                    "mode": "zip_range",
                                                    "url": final_url,
                                                    "zip_size": zip_size,
                                                    "entries": indexed,
                                                }
                                                self._save_remote_index_locked()
                                            return {"remote_mode": "zip_range", "remote_count": len(indexed)}
                    elif status == 200 and (low_path.endswith(".zip") or "zip" in ctype or ".zip" in cdisp):
                        with self.lock:
                            self.remote_index = {"mode": "zip_download_only", "url": final_url, "zip_size": 0, "entries": {}}
                            self._save_remote_index_locked()
                        return {"remote_mode": "zip_download_only", "remote_count": 0}
            except Exception:
                if low_path.endswith(".zip"):
                    with self.lock:
                        self.remote_index = {"mode": "zip_download_only", "url": url, "zip_size": 0, "entries": {}}
                        self._save_remote_index_locked()
                    return {"remote_mode": "zip_download_only", "remote_count": 0}

        if low_path.endswith(".zip"):
            with self.lock:
                self.remote_index = {"mode": "zip_download_only", "url": url, "zip_size": 0, "entries": {}}
                self._save_remote_index_locked()
            return {"remote_mode": "zip_download_only", "remote_count": 0}

        # 2) Folder or manifest.json URL
        manifest_url = url if low_path.endswith(".json") else (url.rstrip("/") + "/manifest.json")
        base_url = url.rsplit("/", 1)[0] + "/" if low_path.endswith(".json") else url.rstrip("/") + "/"
        manifest = None
        try:
            req = urllib.request.Request(manifest_url, headers=headers)
            with urllib.request.urlopen(req, timeout=15) as resp:
                parsed = json.loads(resp.read(2 * 1024 * 1024).decode("utf-8"))
                if isinstance(parsed, dict) and isinstance(parsed.get("files"), dict):
                    manifest = parsed
        except Exception:
            manifest = None

        indexed = {}
        if manifest:
            has_inline_caps = isinstance(manifest.get("captions"), dict)
            with self.lock:
                if manifest.get("name"):
                    self.pack_meta["name"] = str(manifest["name"])
                if manifest.get("lang"):
                    self.pack_meta["lang"] = str(manifest["lang"])
                if has_inline_caps:
                    for vid, txt in manifest["captions"].items():
                        if vid in self.valid_ids and isinstance(txt, str):
                            self.pack_meta["captions"][vid] = txt
                self._save_pack_locked()
            if not has_inline_caps:
                try:
                    creq = urllib.request.Request(urljoin(base_url, "captions.json"), headers=headers)
                    with urllib.request.urlopen(creq, timeout=15) as cresp:
                        cdata = json.loads(cresp.read(2 * 1024 * 1024).decode("utf-8"))
                        if isinstance(cdata, dict):
                            with self.lock:
                                for vid, txt in cdata.items():
                                    if vid in self.valid_ids and isinstance(txt, str):
                                        self.pack_meta["captions"][vid] = txt
                                self._save_pack_locked()
                except Exception:
                    pass
            ports = manifest.get("portraits")
            if isinstance(ports, dict):
                for sp_key, prel in ports.items():
                    canon_sp = PORTRAIT_SPEAKER_ALIAS.get(str(sp_key).strip().lower())
                    if not canon_sp or not isinstance(prel, str) or not prel:
                        continue
                    p_url = prel if re.match(r"^https?://", prel, re.I) else urljoin(base_url, quote(prel.lstrip("/"), safe="/"))
                    pext = "." + prel.split("?", 1)[0].rsplit(".", 1)[-1].lower() if "." in prel else ".png"
                    if pext not in PORTRAIT_EXTS:
                        pext = ".png"
                    pfd, ptmp_name = tempfile.mkstemp(dir=str(self.portraits_dir), suffix=pext + ".tmp")
                    ptmp = Path(ptmp_name)
                    try:
                        preq = urllib.request.Request(p_url, headers=headers)
                        with urllib.request.urlopen(preq, timeout=15) as presp, os.fdopen(pfd, "wb") as pout:
                            pdata = presp.read(MAX_PORTRAIT_BYTES + 1)
                            if 0 < len(pdata) <= MAX_PORTRAIT_BYTES:
                                pout.write(pdata)
                            else:
                                raise ValueError("bad size")
                        self._store_portrait_file(canon_sp, pext, ptmp)
                    except Exception:
                        ptmp.unlink(missing_ok=True)
            for vid, rel in manifest["files"].items():
                if vid in self.valid_ids:
                    rel_s = str(rel)
                    target = rel_s if re.match(r"^https?://", rel_s, re.I) else urljoin(base_url, quote(rel_s.lstrip("/"), safe="/"))
                    ext = "." + rel_s.split("?", 1)[0].rsplit(".", 1)[-1].lower() if "." in rel_s else ".mp3"
                    if ext not in AUDIO_EXTS:
                        ext = ".mp3"
                    indexed[vid] = {"type": "url", "url": target, "ext": ext}
        else:
            for v in self.voices:
                rel_s = format_pattern(pattern, v)
                target = urljoin(base_url, quote(rel_s.lstrip("/"), safe="/"))
                ext = "." + rel_s.split("?", 1)[0].rsplit(".", 1)[-1].lower() if "." in rel_s else ".mp3"
                if ext not in AUDIO_EXTS:
                    ext = ".mp3"
                indexed[v["id"]] = {"type": "url", "url": target, "ext": ext}

        with self.lock:
            self.remote_index = {"mode": "folder", "url": base_url, "zip_size": 0, "entries": indexed}
            self._save_remote_index_locked()
        return {"remote_mode": "folder", "remote_count": len(indexed)}

    def ensure_audio_file(self, vid: str) -> tuple[Path, str] | None:
        """Return local audio file, fetching & lazily caching from remote_index if absent."""
        found = self.audio_file(vid)
        if found:
            return found
        if vid not in self.valid_ids:
            return None
        lk = self._get_fetch_lock(vid)
        with lk:
            found = self.audio_file(vid)
            if found:
                return found
            with self.lock:
                ri_url = str(self.remote_index.get("url") or "")
                zip_size = int(self.remote_index.get("zip_size") or 0)
                entry = self.remote_index.get("entries", {}).get(vid)
            if not entry:
                return None
            ext = str(entry.get("ext") or ".mp3")
            if ext not in AUDIO_EXTS:
                ext = ".mp3"
            fd, tmp_name = tempfile.mkstemp(dir=str(self.audio_dir), suffix=ext + ".tmp")
            tmp_path = Path(tmp_name)
            try:
                if entry.get("type") == "zip" and ri_url and zip_size > 0:
                    raw = self._fetch_remote_zip_entry(ri_url, zip_size, entry, MAX_ENTRY_BYTES)
                    with os.fdopen(fd, "wb") as out:
                        out.write(raw)
                elif entry.get("type") == "url" and entry.get("url"):
                    req = urllib.request.Request(str(entry["url"]), headers={"User-Agent": "LinkNotes/1.6"})
                    with urllib.request.urlopen(req, timeout=25) as resp, os.fdopen(fd, "wb") as out:
                        written = 0
                        while True:
                            chunk = resp.read(65536)
                            if not chunk:
                                break
                            written += len(chunk)
                            if written > MAX_ENTRY_BYTES:
                                raise ValueError("file too large")
                            out.write(chunk)
                        if written == 0:
                            raise ValueError("empty")
                else:
                    os.close(fd)
                    tmp_path.unlink(missing_ok=True)
                    return None
                self._store_audio_file(vid, ext, tmp_path)
            except Exception:
                tmp_path.unlink(missing_ok=True)
                return None
            return self.audio_file(vid)

    def remove_pack(self) -> dict[str, Any]:
        with self.lock:
            if self.audio_dir.is_dir():
                for p in self.audio_dir.iterdir():
                    if p.is_file():
                        p.unlink(missing_ok=True)
            if self.portraits_dir.is_dir():
                for p in self.portraits_dir.iterdir():
                    if p.is_file():
                        p.unlink(missing_ok=True)
            self.pack_meta = {"name": "", "lang": "", "captions": {}}
            self.pack_path.unlink(missing_ok=True)
            return {"ok": True, "local_count": 0}

    def import_zip_file(self, zip_path: Path) -> dict[str, Any]:
        imported = 0
        skipped = 0
        rejected = 0
        captions_added = 0
        portraits_added = 0
        pack_name = ""
        pack_lang = ""
        manifest_rev: dict[str, str] = {}
        manifest_portraits_rev: dict[str, str] = {}
        new_caps: dict[str, str] = {}

        with zipfile.ZipFile(zip_path, "r") as zf:
            infos = zf.infolist()
            # Pass 1: metadata files
            for info in infos:
                if info.is_dir():
                    continue
                if not _is_safe_rel(info.filename):
                    rejected += 1
                    continue
                norm = _norm_rel(info.filename)
                base = norm.rsplit("/", 1)[-1].lower()
                if "__MACOSX/" in norm or base.startswith("."):
                    continue
                if info.file_size > 2 * 1024 * 1024:
                    continue
                if base == "manifest.json":
                    try:
                        m = json.loads(zf.read(info).decode("utf-8"))
                        if isinstance(m, dict):
                            pack_name = str(m.get("name") or pack_name)
                            pack_lang = str(m.get("lang") or pack_lang)
                            files = m.get("files")
                            if isinstance(files, dict):
                                for vid, rel in files.items():
                                    if vid in self.valid_ids and isinstance(rel, str):
                                        rn = _norm_rel(rel).lower()
                                        manifest_rev[rn] = vid
                                        manifest_rev[rn.rsplit("/", 1)[-1]] = vid
                            caps = m.get("captions")
                            if isinstance(caps, dict):
                                for vid, txt in caps.items():
                                    if vid in self.valid_ids and isinstance(txt, str):
                                        new_caps[vid] = txt
                            ports = m.get("portraits")
                            if isinstance(ports, dict):
                                for sp_key, rel in ports.items():
                                    canon_sp = PORTRAIT_SPEAKER_ALIAS.get(str(sp_key).strip().lower())
                                    if canon_sp and isinstance(rel, str):
                                        rn = _norm_rel(rel).lower()
                                        manifest_portraits_rev[rn] = canon_sp
                                        manifest_portraits_rev[rn.rsplit("/", 1)[-1]] = canon_sp
                    except (ValueError, UnicodeDecodeError):
                        pass
                elif base == "captions.json":
                    try:
                        c = json.loads(zf.read(info).decode("utf-8"))
                        if isinstance(c, dict):
                            for vid, txt in c.items():
                                if vid in self.valid_ids and isinstance(txt, str):
                                    new_caps[vid] = txt
                    except (ValueError, UnicodeDecodeError):
                        pass

            # Pass 2: audio clips and optional speaker portraits
            for info in infos:
                if info.is_dir():
                    continue
                if not _is_safe_rel(info.filename):
                    continue
                norm = _norm_rel(info.filename)
                base = norm.rsplit("/", 1)[-1].lower()
                if base in ("manifest.json", "captions.json"):
                    continue
                if info.file_size == 0:
                    skipped += 1
                    continue
                sp, pext = resolve_portrait_speaker(info.filename, manifest_portraits_rev)
                if sp and pext:
                    if info.file_size > MAX_PORTRAIT_BYTES:
                        skipped += 1
                        continue
                    fd, tmp_name = tempfile.mkstemp(dir=str(self.portraits_dir), suffix=pext + ".tmp")
                    tmp_path = Path(tmp_name)
                    try:
                        written = 0
                        with os.fdopen(fd, "wb") as out, zf.open(info, "r") as src:
                            while True:
                                chunk = src.read(65536)
                                if not chunk:
                                    break
                                written += len(chunk)
                                if written > MAX_PORTRAIT_BYTES:
                                    raise ValueError("portrait too large")
                                out.write(chunk)
                        self._store_portrait_file(sp, pext, tmp_path)
                        portraits_added += 1
                    except Exception:
                        tmp_path.unlink(missing_ok=True)
                        skipped += 1
                    continue
                if info.file_size > MAX_ENTRY_BYTES:
                    skipped += 1
                    continue
                vid, ext = resolve_voice_id(info.filename, self.valid_ids, manifest_rev)
                if not vid or not ext:
                    skipped += 1
                    continue
                fd, tmp_name = tempfile.mkstemp(dir=str(self.audio_dir), suffix=ext + ".tmp")
                tmp_path = Path(tmp_name)
                try:
                    written = 0
                    with os.fdopen(fd, "wb") as out, zf.open(info, "r") as src:
                        while True:
                            chunk = src.read(65536)
                            if not chunk:
                                break
                            written += len(chunk)
                            if written > MAX_ENTRY_BYTES:
                                raise ValueError("entry too large")
                            out.write(chunk)
                    self._store_audio_file(vid, ext, tmp_path)
                    imported += 1
                except Exception:
                    tmp_path.unlink(missing_ok=True)
                    skipped += 1

        with self.lock:
            if pack_name:
                self.pack_meta["name"] = pack_name
            if pack_lang:
                self.pack_meta["lang"] = pack_lang
            if new_caps:
                self.pack_meta["captions"].update(new_caps)
                captions_added = len(new_caps)
            if pack_name or pack_lang or new_caps:
                self._save_pack_locked()

        return {
            "imported": imported,
            "skipped": skipped,
            "rejected": rejected,
            "captions": captions_added,
            "portraits": portraits_added,
            "local_count": len(self.local_files()),
        }

    def import_single_file(self, filename: str, src_path: Path) -> dict[str, Any]:
        base = _norm_rel(filename).rsplit("/", 1)[-1].lower()
        if base in ("captions.json", "manifest.json"):
            raw = src_path.read_text(encoding="utf-8")
            obj = json.loads(raw)
            if not isinstance(obj, dict):
                raise ValueError("Expected JSON object")
            caps_src = obj.get("captions", obj) if base == "manifest.json" else obj
            added = 0
            with self.lock:
                if base == "manifest.json":
                    if obj.get("name"):
                        self.pack_meta["name"] = str(obj["name"])
                    if obj.get("lang"):
                        self.pack_meta["lang"] = str(obj["lang"])
                if isinstance(caps_src, dict):
                    for vid, txt in caps_src.items():
                        if vid in self.valid_ids and isinstance(txt, str):
                            self.pack_meta["captions"][vid] = txt
                            added += 1
                self._save_pack_locked()
            return {"imported": 0, "skipped": 0, "rejected": 0, "captions": added, "local_count": len(self.local_files())}

        sp, pext = resolve_portrait_speaker(filename)
        if sp and pext:
            if src_path.stat().st_size > MAX_PORTRAIT_BYTES:
                raise ValueError("Portrait image exceeds 2 MB limit")
            dest_tmp = self.portraits_dir / f"{sp}{pext}.tmp"
            shutil.copyfile(src_path, dest_tmp)
            self._store_portrait_file(sp, pext, dest_tmp)
            return {"imported": 0, "skipped": 0, "rejected": 0, "captions": 0, "portraits": 1, "speaker": sp, "local_count": len(self.local_files())}

        vid, ext = resolve_voice_id(filename, self.valid_ids)
        if not vid or not ext:
            raise ValueError(f"Could not match filename to a Voice Memory: {filename}")
        dest_tmp = self.audio_dir / f"{vid}{ext}.tmp"
        shutil.copyfile(src_path, dest_tmp)
        self._store_audio_file(vid, ext, dest_tmp)
        return {"imported": 1, "skipped": 0, "rejected": 0, "captions": 0, "id": vid, "local_count": len(self.local_files())}

    def import_stream_file(self, filename: str, tmp_path: Path) -> dict[str, Any]:
        low = (filename or "").lower()
        is_zip = low.endswith(".zip")
        if not is_zip:
            try:
                is_zip = zipfile.is_zipfile(tmp_path)
            except OSError:
                is_zip = False
        if is_zip:
            return self.import_zip_file(tmp_path)
        return self.import_single_file(filename, tmp_path)

    def start_download(self, url_override: str | None = None) -> dict[str, Any]:
        with self.lock:
            if self.download_state["running"]:
                return dict(self.download_state)
            url = validate_base_url(url_override if url_override is not None else self.config["base_url"])
            if not url:
                raise ValueError("No Pack URL configured")
            if url_override is not None:
                self.config["base_url"] = url
                self._save_state_locked()
            pattern = self.config["pattern"] or DEFAULT_PATTERN
            self._cancel_event.clear()
            self.download_state = {
                "running": True,
                "phase": "starting",
                "done": 0,
                "total": 0,
                "downloaded": 0,
                "skipped": 0,
                "failed": 0,
                "bytes_done": 0,
                "bytes_total": 0,
                "error": "",
            }
            snap = dict(self.download_state)
        t = threading.Thread(target=self._download_worker, args=(url, pattern), daemon=True)
        t.start()
        return snap

    def cancel_download(self) -> dict[str, Any]:
        self._cancel_event.set()
        with self.lock:
            return dict(self.download_state)

    def _download_worker(self, url: str, pattern: str) -> None:
        headers = {"User-Agent": "LinkNotes/1.6"}
        tmp_zip: Path | None = None
        try:
            low_path = url.split("?", 1)[0].lower()
            if low_path.endswith(".zip"):
                self._download_zip(url, headers)
                return

            manifest = None
            base_url = url.rsplit("/", 1)[0] + "/" if low_path.endswith(".json") else url.rstrip("/") + "/"

            # Probe extensionless URLs directly (handles redirects to zip blobs like Dropbox/Pixeldrain/R2)
            if not low_path.endswith(".json"):
                try:
                    req = urllib.request.Request(url, headers=headers)
                    with urllib.request.urlopen(req, timeout=60) as resp:
                        ctype = (resp.headers.get("Content-Type") or "").lower()
                        cdisp = (resp.headers.get("Content-Disposition") or "").lower()
                        head = resp.read(4)
                        if "zip" in ctype or ".zip" in cdisp or head == b"PK\x03\x04":
                            self._stream_zip_response(resp, head)
                            return
                        if "json" in ctype or head.startswith(b"{"):
                            raw = head + resp.read(2 * 1024 * 1024)
                            parsed = json.loads(raw.decode("utf-8"))
                            if isinstance(parsed, dict) and isinstance(parsed.get("files"), dict):
                                manifest = parsed
                                final_url = resp.geturl().split("?", 1)[0]
                                if final_url.lower().endswith(".json"):
                                    base_url = final_url.rsplit("/", 1)[0] + "/"
                except (urllib.error.HTTPError, urllib.error.URLError, ValueError, OSError):
                    pass

            if manifest is None:
                manifest_url = url if low_path.endswith(".json") else (url.rstrip("/") + "/manifest.json")
                try:
                    req = urllib.request.Request(manifest_url, headers=headers)
                    with urllib.request.urlopen(req, timeout=15) as resp:
                        ctype = (resp.headers.get("Content-Type") or "").lower()
                        head = resp.read(4)
                        if "zip" in ctype or head == b"PK\x03\x04":
                            self._stream_zip_response(resp, head)
                            return
                        data = head + resp.read(2 * 1024 * 1024)
                        parsed = json.loads(data.decode("utf-8"))
                        if isinstance(parsed, dict) and isinstance(parsed.get("files"), dict):
                            manifest = parsed
                except (urllib.error.HTTPError, urllib.error.URLError, ValueError, OSError):
                    manifest = None

            if manifest:
                has_inline_caps = isinstance(manifest.get("captions"), dict)
                with self.lock:
                    if manifest.get("name"):
                        self.pack_meta["name"] = str(manifest["name"])
                    if manifest.get("lang"):
                        self.pack_meta["lang"] = str(manifest["lang"])
                    if has_inline_caps:
                        for vid, txt in manifest["captions"].items():
                            if vid in self.valid_ids and isinstance(txt, str):
                                self.pack_meta["captions"][vid] = txt
                    self._save_pack_locked()
                if not has_inline_caps:
                    try:
                        creq = urllib.request.Request(urljoin(base_url, "captions.json"), headers=headers)
                        with urllib.request.urlopen(creq, timeout=15) as cresp:
                            cdata = json.loads(cresp.read(2 * 1024 * 1024).decode("utf-8"))
                            if isinstance(cdata, dict):
                                with self.lock:
                                    for vid, txt in cdata.items():
                                        if vid in self.valid_ids and isinstance(txt, str):
                                            self.pack_meta["captions"][vid] = txt
                                    self._save_pack_locked()
                    except (urllib.error.HTTPError, urllib.error.URLError, ValueError, OSError):
                        pass
                ports = manifest.get("portraits")
                if isinstance(ports, dict):
                    for sp_key, prel in ports.items():
                        canon_sp = PORTRAIT_SPEAKER_ALIAS.get(str(sp_key).strip().lower())
                        if not canon_sp or not isinstance(prel, str) or not prel:
                            continue
                        p_url = prel if re.match(r"^https?://", prel, re.I) else urljoin(base_url, quote(prel.lstrip("/"), safe="/"))
                        pext = "." + prel.split("?", 1)[0].rsplit(".", 1)[-1].lower() if "." in prel else ".png"
                        if pext not in PORTRAIT_EXTS:
                            pext = ".png"
                        pfd, ptmp_name = tempfile.mkstemp(dir=str(self.portraits_dir), suffix=pext + ".tmp")
                        ptmp = Path(ptmp_name)
                        try:
                            preq = urllib.request.Request(p_url, headers=headers)
                            with urllib.request.urlopen(preq, timeout=15) as presp, os.fdopen(pfd, "wb") as pout:
                                written = 0
                                while True:
                                    chunk = presp.read(65536)
                                    if not chunk:
                                        break
                                    written += len(chunk)
                                    if written > MAX_PORTRAIT_BYTES:
                                        raise ValueError("portrait too large")
                                    pout.write(chunk)
                                if written == 0:
                                    raise ValueError("empty portrait")
                            self._store_portrait_file(canon_sp, pext, ptmp)
                        except Exception:
                            ptmp.unlink(missing_ok=True)
                items = [(vid, str(rel)) for vid, rel in manifest["files"].items() if vid in self.valid_ids]
            else:
                items = [(v["id"], format_pattern(pattern, v)) for v in self.voices]

            local = self.local_files()
            with self.lock:
                self.download_state.update({"phase": "downloading", "total": len(items), "done": 0})

            for idx, (vid, rel) in enumerate(items, 1):
                if self._cancel_event.is_set():
                    with self.lock:
                        self.download_state.update({"running": False, "phase": "cancelled"})
                    return
                if vid in local:
                    with self.lock:
                        self.download_state["skipped"] += 1
                        self.download_state["done"] = idx
                    continue
                target_url = rel if re.match(r"^https?://", rel, re.I) else urljoin(base_url, quote(rel.lstrip("/"), safe="/"))
                ext = "." + rel.split("?", 1)[0].rsplit(".", 1)[-1].lower() if "." in rel else ".mp3"
                if ext not in AUDIO_EXTS:
                    ext = ".mp3"
                fd, tmp_name = tempfile.mkstemp(dir=str(self.audio_dir), suffix=ext + ".tmp")
                tmp_path = Path(tmp_name)
                try:
                    req = urllib.request.Request(target_url, headers=headers)
                    with urllib.request.urlopen(req, timeout=20) as resp, os.fdopen(fd, "wb") as out:
                        written = 0
                        while True:
                            if self._cancel_event.is_set():
                                raise InterruptedError("cancelled")
                            chunk = resp.read(65536)
                            if not chunk:
                                break
                            written += len(chunk)
                            if written > MAX_ENTRY_BYTES:
                                raise ValueError("file too large")
                            out.write(chunk)
                    self._store_audio_file(vid, ext, tmp_path)
                    with self.lock:
                        self.download_state["downloaded"] += 1
                        self.download_state["done"] = idx
                except InterruptedError:
                    tmp_path.unlink(missing_ok=True)
                    with self.lock:
                        self.download_state.update({"running": False, "phase": "cancelled"})
                    return
                except Exception:
                    tmp_path.unlink(missing_ok=True)
                    with self.lock:
                        self.download_state["failed"] += 1
                        self.download_state["done"] = idx

            with self.lock:
                self.download_state.update({"running": False, "phase": "done"})
        except Exception as exc:
            with self.lock:
                self.download_state.update({"running": False, "phase": "error", "error": str(exc)})
        finally:
            if tmp_zip is not None:
                tmp_zip.unlink(missing_ok=True)

    def _stream_zip_response(self, resp: Any, prefix: bytes = b"") -> None:
        fd, tmp_name = tempfile.mkstemp(dir=str(self.storage_dir), suffix=".zip.tmp")
        tmp_zip = Path(tmp_name)
        try:
            with self.lock:
                self.download_state["phase"] = "downloading_zip"
                self.download_state["bytes_total"] = int(resp.headers.get("Content-Length") or 0)
            done = 0
            with os.fdopen(fd, "wb") as out:
                if prefix:
                    out.write(prefix)
                    done += len(prefix)
                    with self.lock:
                        self.download_state["bytes_done"] = done
                while True:
                    if self._cancel_event.is_set():
                        with self.lock:
                            self.download_state.update({"running": False, "phase": "cancelled"})
                        return
                    chunk = resp.read(65536)
                    if not chunk:
                        break
                    done += len(chunk)
                    if done > MAX_IMPORT_BYTES:
                        raise ValueError("Archive exceeds 512 MB limit")
                    out.write(chunk)
                    with self.lock:
                        self.download_state["bytes_done"] = done
            with self.lock:
                self.download_state["phase"] = "extracting"
            res = self.import_zip_file(tmp_zip)
            with self.lock:
                self.download_state.update({
                    "running": False,
                    "phase": "done",
                    "downloaded": res["imported"],
                    "skipped": res["skipped"],
                    "done": res["imported"],
                    "total": res["imported"],
                })
        finally:
            tmp_zip.unlink(missing_ok=True)

    def _download_zip(self, url: str, headers: dict[str, str]) -> None:
        with self.lock:
            self.download_state["phase"] = "downloading_zip"
        req = urllib.request.Request(url, headers=headers)
        with urllib.request.urlopen(req, timeout=60) as resp:
            self._stream_zip_response(resp)
