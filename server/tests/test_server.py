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
            "saves", "auth.json", "notes*", "itembox.json", "autobuilds*", "photos*", "live_flags.json", "__pycache__", "tests"))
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
