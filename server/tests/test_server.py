#!/usr/bin/env python3
"""Talks to a running server like a phone, a browser or the Switch 2 would.

    python3 server/tests/test_server.py                     starts a copy of server.py with empty data
    python3 server/tests/test_server.py HTTP_PORT UDP_PORT  uses a test server that is already running
                                                            (never your own: it adds and changes data)
"""
from __future__ import annotations

import json
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "tests"))

from test_parser import build_synthetic_save  # noqa: E402

HTTP, UDP, TOKEN = 0, 0, ""


def ask(method: str, path: str, body: bytes | dict = b"", length: int | None = None, **headers: str) -> tuple[int, bytes]:
    if isinstance(body, dict):
        body = json.dumps(body).encode()
    head = {"Host": f"127.0.0.1:{HTTP}", "Content-Length": str(len(body) if length is None else length), "Connection": "close"}
    head |= {k.replace("_", "-"): v for k, v in headers.items()}
    with socket.create_connection(("127.0.0.1", HTTP), timeout=10) as s:
        s.sendall(f"{method} {path} HTTP/1.1\r\n".encode() + b"".join(f"{k}: {v}\r\n".encode() for k, v in head.items()) + b"\r\n")
        s.sendall(body)
        s.shutdown(socket.SHUT_WR)
        got = b""
        try:
            while chunk := s.recv(65536):
                got += chunk
        except ConnectionResetError:
            pass
    if not got:
        return 0, b""
    top, _, rest = got.partition(b"\r\n\r\n")
    return int(top.split()[1]), rest


def api(path: str) -> dict:
    code, body = ask("GET", path)
    assert code == 200, (path, code, body[:200])
    return json.loads(body, parse_constant=lambda c: (_ for _ in ()).throw(ValueError(c)))


def udp(**packet: object) -> None:
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.sendto(json.dumps({"tok": TOKEN, **packet}).encode(), ("127.0.0.1", UDP))
    time.sleep(0.2)


def test_game_data_is_not_a_position() -> None:
    udp(type="flags", cat="cave", sz=4, off=0, hex="01000000", bits=32)
    live = api("/api/live")
    assert live["packet_count"] == 1 and not live["active"], live
    udp(type="pos", x=1, y=-100, z=2, fx=0, fy=0, fz=-1)
    live = api("/api/live")
    assert live["active"] and live["layer"] == "surface", live  # a deep cave, not the Depths


def test_other_websites() -> None:
    for host in ("evil.example", f"evil.example:{HTTP}", "127.0.0.1.evil.example"):
        assert ask("GET", "/api/state", Host=host)[0] == 401, host
    before = len(api("/api/notes"))
    for origin in ("http://evil.example", "null", "http://127.0.0.1:1"):
        assert ask("POST", "/api/notes", {"title": "x"}, Origin=origin, Content_Type="text/plain")[0] == 403, origin
        assert ask("DELETE", "/api/notes/x", Origin=origin)[0] == 403, origin
    assert len(api("/api/notes")) == before
    rev = api("/api/live")["sharing_rev"]
    assert ask("POST", "/api/notes", {"title": "ok"}, Origin=f"http://127.0.0.1:{HTTP}")[0] == 200
    assert api("/api/live")["sharing_rev"] > rev, "other devices must hear about a new note"
    assert ask("GET", "/api/state", Host=f"localhost:{HTTP}")[0] == 200
    assert ask("GET", "/api/state", Host="local", X_Bridge_Token=TOKEN)[0] == 200  # what the bridge sends


def test_cut_off_save() -> None:
    save = build_synthetic_save([(1, 1)] * 50, [11, 22, 33], (10.0, 20.0, 30.0))
    assert ask("POST", "/api/upload", save, X_Filename="good.sav")[0] == 200
    stamp = api("/api/live")["save_ts"]
    time.sleep(1.1)
    assert ask("POST", "/api/upload", save[:-8], X_Filename="cut.sav")[0] == 400, "no end"
    assert ask("POST", "/api/upload", save, length=len(save) + 1000, X_Filename="cut.sav")[0] == 400, "stopped halfway"
    assert api("/api/live")["save_ts"] == stamp, "a cut off save replaced the good one"


def test_sizes() -> None:
    for length in (10**9, -5):
        assert ask("POST", "/api/upload", b"", length=length)[0] == 413, length
    assert ask("POST", "/api/upload", b"", length=10**6, Host="phone.lan")[0] == 401
    huge = struct.pack("<4sIII6I", b"ZCMB", 0x7FFFFFFF, 0, 0, *[0] * 6) + b"x" * 100
    assert ask("POST", "/api/bridge/combine/create", huge)[0] == 400
    huge = struct.pack("<4sIIII", b"ZPHO", 0x7FFFFFFF, 1, 1, 0) + b"x" * 100
    assert ask("POST", "/api/bridge/photo/create", huge)[0] == 400


def test_bad_values() -> None:
    assert ask("POST", "/api/live", b'{"x": NaN, "y": 1, "z": 1}')[0] == 400
    assert ask("POST", "/api/notes", b"[1]")[0] == 400
    assert ask("POST", "/api/notes", b"{")[0] == 400
    api("/api/live")
    code, body = ask("POST", "/api/notes", {"title": "t", "layer": "moon"})
    assert code == 200 and json.loads(body)["layer"] == "surface"
    code, body = ask("POST", "/api/autobuilds", {"name": "Bike", "parts": "2 fans"})
    assert code == 200 and json.loads(body)["parts"] == "2 fans"


def test_pairing() -> None:
    def pair(code: str) -> int:
        return ask("POST", "/api/pair", {"code": code}, Host="phone.lan")[0]

    made = json.loads(ask("POST", "/api/pair-code")[1])
    assert re.fullmatch(r"\d{3}-\d{3}", made["formatted"]), made
    assert pair(made["formatted"]) == 200 and pair(made["code"]) == 401  # works once
    code = json.loads(ask("POST", "/api/pair-code")[1])["code"]
    wrong = "111111" if code != "111111" else "222222"
    assert [pair(wrong) for _ in range(5)] == [401] * 5
    assert pair(code) == 401, "guessing must end the code"


def test_unreadable_lists(folder: Path) -> None:
    """A damaged notes file is kept, not replaced by an empty list."""
    notes = folder / "data" / "notes.json"
    notes.write_text('[{"id": "a", "ti')
    subprocess.run([sys.executable, "-c", "import server"], cwd=folder, check=True)
    assert (folder / "data" / "notes.json.bad").read_text().startswith('[{"id": "a"') and not notes.exists()


def test_voices_api_and_sync() -> None:
    import io
    import zipfile
    from server import Choice

    # Choice v3 migration adds bit 256 (Voice Memories) and accepts only=9 / kinds=511
    old = Choice({"v": 2, "rev": 2, "goal": 0, "only": 0, "kinds": 129, "skips": []}).json()
    assert old["kinds"] == (129 | 256), old
    c = Choice()
    assert c.change({"only": 9, "kinds": 511}) and c.json()["only"] == 9 and c.json()["kinds"] == 511

    status, raw = ask("GET", "/api/voices")
    assert status == 200, status
    data = json.loads(raw)
    assert len(data["voices"]) == 240 and data["rev"] == 0 and data["heard"] == []

    # Mark heard (phone bumps rev to even)
    status, raw = ask("POST", "/api/voices/heard", {"id": "rauru_001", "heard": True})
    assert status == 200, status
    h = json.loads(raw)
    assert h["rev"] == 2 and h["heard"] == ["rauru_001"], h
    _, lv_raw = ask("GET", "/api/live")
    assert json.loads(lv_raw)["voice_rev"] == 2

    # UDP vr mismatch gets LNVOICE reply
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind(("127.0.0.1", 0))
        s.settimeout(1.5)
        pos_pkt = json.dumps({"type": "pos", "x": 1, "y": 150, "z": 2, "vr": 0, "tok": TOKEN}).encode()
        s.sendto(pos_pkt, ("127.0.0.1", UDP))
        reply, _ = s.recvfrom(2048)
        text = reply.decode()
        assert text.startswith("LNVOICE\n") and "rev=2\n" in text and "heard=00000001" in text, text

        # Switch sends newer odd rev with bit 1 (rauru_002) and bit 0 (rauru_001)
        heard_hex = "00000003" + "00000000" * 7
        vpkt = json.dumps({"type": "voices", "rev": 3, "heard": heard_hex, "tok": TOKEN}).encode()
        s.sendto(vpkt, ("127.0.0.1", UDP))
        time.sleep(0.15)
    _, raw = ask("GET", "/api/voices")
    v2 = json.loads(raw)
    assert v2["rev"] == 3 and set(v2["heard"]) == {"rauru_001", "rauru_002"}, v2

    # Synthetic .zip import (folder alias, canonical id, sequential 240, manifest, captions, zip-slip)
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w") as zf:
        zf.writestr("manifest.json", json.dumps({
            "name": "Test Pack",
            "lang": "en",
            "files": {"zelda_002": "custom/track_b.ogg"},
            "captions": {"rauru_001": "Test caption one"},
            "portraits": {"zelda": "portraits/zelda.png"},
        }))
        zf.writestr("captions.json", json.dumps({"kohga_055": "Final Kohga caption"}))
        zf.writestr("portraits/zelda.png", b"\x89PNG\r\n\x1a\nTESTPNG")
        zf.writestr("rauru/001.mp3", b"ID3-TEST-AUDIO-0123456789")
        zf.writestr("zelda_001.opus", b"OggS-TEST-ZELDA")
        zf.writestr("custom/track_b.ogg", b"OggS-MANIFEST")
        zf.writestr("240.m4a", b"M4A-KOHGA-055")
        zf.writestr("../evil.mp3", b"BAD")
    zbytes = buf.getvalue()
    status, raw = ask("POST", "/api/voices/import", zbytes, X_Filename="test-pack.zip")
    assert status == 200, (status, raw)
    imp = json.loads(raw)
    assert imp["imported"] == 4 and imp["rejected"] == 1 and imp["captions"] == 2 and imp["portraits"] == 1 and imp["local_count"] == 4, imp

    _, raw = ask("GET", "/api/voices")
    v3 = json.loads(raw)
    assert v3["portraits"] == ["zelda"], v3
    status, port_bytes = ask("GET", "/api/voices/portrait/zelda")
    assert status == 200 and port_bytes == b"\x89PNG\r\n\x1a\nTESTPNG"
    status, _ = ask("GET", "/api/voices/portrait/rauru")
    assert status == 404

    # Audio GET (200) and Range request (206)
    with socket.create_connection(("127.0.0.1", HTTP), timeout=5) as s:
        s.sendall(f"GET /api/voices/audio/rauru_001 HTTP/1.1\r\nHost: 127.0.0.1:{HTTP}\r\nRange: bytes=0-3\r\nConnection: close\r\n\r\n".encode())
        resp = b""
        while chunk := s.recv(65536):
            resp += chunk
    head, body = resp.split(b"\r\n\r\n", 1)
    assert b"206 Partial Content" in head and b"Accept-Ranges: bytes" in head and body == b"ID3-", (head, body)
    status, full_audio = ask("GET", "/api/voices/audio/rauru_001")
    assert status == 200 and full_audio == b"ID3-TEST-AUDIO-0123456789"

    # Pack config validation and cleanup
    status, _ = ask("POST", "/api/voices/config", {"base_url": "ftp://bad.example/pack"})
    assert status == 400
    status, raw = ask("POST", "/api/voices/config", {"base_url": "https://example.com/voices/", "pattern": "{speaker}/{num3}.opus", "auto_play": False, "replay_heard": True})
    assert status == 200 and json.loads(raw)["base_url"] == "https://example.com/voices/"
    status, raw = ask("DELETE", "/api/voices/pack")
    assert status == 200 and json.loads(raw)["local_count"] == 0

    # Custom Pack URL download: direct .zip and extensionless 302 redirect to octet-stream zip blob
    import http.server
    import threading

    class PackHandler(http.server.BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_GET(self):
            if self.path == "/dl/pack":
                self.send_response(302)
                self.send_header("Location", "/blob")
                self.end_headers()
                return
            if self.path in ("/pack.zip", "/blob"):
                rng = self.headers.get("Range")
                total = len(zbytes)
                if rng and rng.startswith("bytes="):
                    spec = rng[6:].split(",", 1)[0].strip()
                    if spec.startswith("-"):
                        n = int(spec[1:])
                        start = max(0, total - n)
                        end = total - 1
                    else:
                        a, b = spec.split("-", 1)
                        start = int(a) if a else 0
                        end = min(total - 1, int(b)) if b else total - 1
                    body = zbytes[start : end + 1]
                    self.send_response(206)
                    self.send_header("Content-Type", "application/octet-stream")
                    self.send_header("Accept-Ranges", "bytes")
                    self.send_header("Content-Range", f"bytes {start}-{end}/{total}")
                    self.send_header("Content-Length", str(len(body)))
                    self.end_headers()
                    self.wfile.write(body)
                    return
                self.send_response(200)
                self.send_header("Content-Type", "application/octet-stream")
                self.send_header("Accept-Ranges", "bytes")
                self.send_header("Content-Length", str(total))
                self.end_headers()
                self.wfile.write(zbytes)
                return
            self.send_response(404)
            self.end_headers()

    httpd = http.server.ThreadingHTTPServer(("127.0.0.1", 0), PackHandler)
    pport = httpd.server_address[1]
    t = threading.Thread(target=httpd.serve_forever, daemon=True)
    t.start()
    try:
        # On-demand streaming index from remote .zip via HTTP Range + lazy per-clip cache
        ask("DELETE", "/api/voices/pack")
        status, raw = ask("POST", "/api/voices/config", {"base_url": f"http://127.0.0.1:{pport}/pack.zip", "reindex": True})
        assert status == 200, (status, raw)
        cfg = json.loads(raw)
        assert cfg["remote_mode"] == "zip_range" and cfg["remote_count"] == 4, cfg
        _, raw = ask("GET", "/api/voices")
        vr = json.loads(raw)
        assert vr["local"] == {} and len(vr["remote"]) == 4 and vr["portraits"] == ["zelda"] and "rauru_001" in vr["captions"], (vr["local"], vr["remote"], vr["portraits"])
        # Fetch single clip on demand -> caches ONLY rauru_001 locally
        status, streamed = ask("GET", "/api/voices/audio/rauru_001")
        assert status == 200 and streamed == b"ID3-TEST-AUDIO-0123456789", (status, streamed)
        _, raw = ask("GET", "/api/voices")
        vr2 = json.loads(raw)
        assert vr2["local"] == {"rauru_001": ".mp3"}, vr2["local"]

        for ep in (f"http://127.0.0.1:{pport}/pack.zip", f"http://127.0.0.1:{pport}/dl/pack"):
            ask("DELETE", "/api/voices/pack")
            status, raw = ask("POST", "/api/voices/download", {"url": ep})
            assert status == 200, (ep, status, raw)
            for _ in range(50):
                _, raw = ask("GET", "/api/voices/download-status")
                st = json.loads(raw)
                if not st["running"]:
                    break
                time.sleep(0.05)
            assert st["phase"] == "done" and st["downloaded"] == 4, (ep, st)
            _, raw = ask("GET", "/api/voices")
            vv = json.loads(raw)
            assert len(vv["local"]) == 4 and vv["portraits"] == ["zelda"] and "rauru_001" in vv["captions"], (ep, vv["local"], vv["portraits"])
    finally:
        httpd.shutdown()
        httpd.server_close()
        ask("DELETE", "/api/voices/pack")


def run_all() -> list[str]:
    failed = []
    for name, test in list(globals().items()):
        if name.startswith("test_") and name != "test_unreadable_lists":
            try:
                test()
                print("ok  ", name)
            except Exception as exc:
                failed.append(name)
                print("FAIL", name, type(exc).__name__, str(exc)[:160])
    return failed


def free_port(kind: int) -> int:
    with socket.socket(socket.AF_INET, kind) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def main() -> None:
    global HTTP, UDP, TOKEN
    if len(sys.argv) > 1:
        HTTP, UDP = int(sys.argv[1]), int(sys.argv[2])
        TOKEN = sys.argv[3] if len(sys.argv) > 3 else api("/api/state")["bridge_token"]
        sys.exit(1 if run_all() else 0)
    HTTP, UDP = free_port(socket.SOCK_STREAM), free_port(socket.SOCK_DGRAM)
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp) / "server"
        shutil.copytree(ROOT, folder, ignore=shutil.ignore_patterns(
            "saves", "auth.json", "notes*", "itembox.json", "autobuilds*", "photos*", "live_flags.json", "voices", "__pycache__", "tests"))
        env = {**os.environ, "PORT": str(HTTP), "UDP_PORT": str(UDP)}
        proc = subprocess.Popen([sys.executable, "server.py"], cwd=folder, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            for _ in range(100):
                try:
                    socket.create_connection(("127.0.0.1", HTTP), timeout=1).close()
                    break
                except OSError:
                    time.sleep(0.1)
            TOKEN = json.loads((folder / "data" / "auth.json").read_text())["token"]
            failed = run_all()
        finally:
            proc.terminate()
            proc.wait()
        test_unreadable_lists(folder)
        print("ok   test_unreadable_lists")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
