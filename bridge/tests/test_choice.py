#!/usr/bin/env python3
"""The phone, the bridge and the overlay agree on what the player follows, whoever changed it last.

Runs their own code: Choice in server.py (and Choice.java, when given as a command), [choice] in bridge.c
and overlay/source/choice.hpp, connected over UDP on this computer."""
from __future__ import annotations

import json
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "server"))
from server import Choice  # noqa: E402

TOKEN = "a" * 64


class Program:
    def __init__(self, *cmd: str) -> None:
        self.p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)

    def __call__(self, line: str) -> list[str]:
        self.p.stdin.write(line + "\n")
        self.p.stdin.flush()
        return self.p.stdout.readline().split()


class Phone:
    """The phone's end of the socket, with the server's own class."""

    def __init__(self, choice) -> None:
        self.choice, self.now, self.got = choice, 0.0, []
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind(("127.0.0.1", 0))
        self.sock.settimeout(0.05)
        self.port = self.sock.getsockname()[1]

    def look(self) -> None:
        try:
            data, addr = self.sock.recvfrom(4096)
        except TimeoutError:
            return
        o = json.loads(data)
        assert o["tok"] == TOKEN
        self.got.append(o["type"])
        self.now += 2
        if o["type"] == "choice":
            self.choice.take(o)
        elif (answer := self.choice.answer(o["ch"], TOKEN, self.now)):
            self.sock.sendto(answer.encode(), addr)


class JavaChoice:
    """Choice.java behind the same methods."""

    def __init__(self, cmd: list[str]) -> None:
        self.run = Program(*cmd)
        self.p = self.run.p

    def _call(self, *parts) -> dict:
        self.p.stdin.write(json.dumps(parts) + "\n")
        self.p.stdin.flush()
        got = json.loads(self.p.stdout.readline())
        if "err" in got:
            raise ValueError(got["err"])
        return got

    def change(self, o): return self._call("change", o)["r"]
    def take(self, o): return self._call("take", o)["r"]
    def answer(self, theirs, token, now): return self._call("answer", theirs, token, now).get("r")
    def json(self): return self._call("json")["r"]


def check(choice, tmp: Path) -> None:
    phone = Phone(choice)
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    game, overlay = [Program(str(tmp / "bridge"), TOKEN)], Program(str(tmp / "overlay"), str(port))

    def turn() -> None:
        """What happens in about three seconds of play."""
        bridge = game[0]
        for _ in range(2):
            bridge(f"p {phone.port}"); phone.look()
            time.sleep(0.01); bridge(f"r {phone.port}"); phone.look()
            bridge(f"o {port}"); time.sleep(0.01); overlay("l")
            time.sleep(0.01); bridge(f"r {phone.port}"); phone.look()

    def same(rev: int, goal: int, only: int, kinds: int, skips: list[int]) -> None:
        turn()
        assert choice.json() == {"rev": rev, "goal": goal, "only": only, "kinds": kinds, "skips": [f"{k:016x}" for k in skips]}, choice.json()
        got = overlay("l")
        assert got == [str(x) for x in (rev, goal, only, kinds, *skips)], got
        got = game[0]("s 0")
        assert rev or got[0] == "0"
        assert not rev or got[:5] == [str(x) for x in (rev, goal, only, kinds, len(skips))] and got[7:] == [f"{k:016x}" for k in skips], got

    same(0, 0, 0, 511, [])                                   # nothing chosen: nothing changes
    assert choice.change({"goal": 0xFEDCBA98}) and not choice.change({"goal": 0xFEDCBA98})
    same(2, 0xFEDCBA98, 0, 511, [])                          # app to Switch
    big = 0xF123456789ABCDEF
    overlay(f"c 0 3 5 {big}")
    same(3, 0, 3, 5, [big])                                  # Switch to app
    choice.change({"kinds": 0, "skips": []})
    same(4, 0, 3, 0, [])
    overlay("c 7 0 1 0"); overlay("c 8 0 1 0")               # two quick changes
    same(7, 8, 0, 1, [])
    # The Switch changed something the app hasn't seen yet: one step made in the app leaves that alone.
    flag = 0x1234ABCD
    key = lambda n: f"{flag:08x}{n:08x}"
    overlay(f"c 8 0 9 {big}")
    same(9, 8, 0, 9, [big])
    assert choice.change({"skip": key(1)}) and not choice.change({"skip": key(1)})
    assert choice.change({"skip": key(2)}) and choice.change({"off": 8}) and choice.change({"on": 2}) and not choice.change({"on": 1})
    same(16, 8, 0, 3, [big, int(key(1), 16), int(key(2), 16)])
    assert choice.change({"goal": flag, "only": 0, "unskip": f"{flag:08x}"})
    same(18, flag, 0, 3, [big])
    choice.change({"goal": 8, "kinds": 1})
    # The phone's clock is set back: it still answers, at most once a second.
    assert choice.answer(1, TOKEN, phone.now + 5000) and choice.answer(1, TOKEN, phone.now) and not choice.answer(1, TOKEN, phone.now + 0.5)
    many = list(range(1 << 60, (1 << 60) + 64))
    choice.change({"skips": [f"{k:016x}" for k in [5, *many]]})  # the most that fits; the oldest one goes
    same(22, 8, 0, 1, many)
    phone.got.clear(); turn()
    assert phone.got == ["pos"] * 2, phone.got               # in agreement: nothing but positions
    game[0].p.stdin.close()                                  # the game was started again: its bridge knows nothing
    bridge = game[0] = Program(str(tmp / "bridge"), TOKEN)
    same(22, 8, 0, 1, many)
    # Bad input is refused
    for bad in ({"goal": -1}, {"only": 10}, {"kinds": 512}, {"skips": ["x"]}, {"skips": ["A" * 16]}, {"goal": 1 << 32},
                {"skip": "x"}, {"skip": key(3), "skips": []}, {"unskip": ""}, {"unskip": 5}, {"on": 512}, {"off": -1}, {"on": 2, "kinds": 0}):
        before = choice.json()
        try:
            choice.change(bad)
            raise SystemExit(f"accepted {bad}")
        except (ValueError, TypeError, RuntimeError):
            pass
        assert choice.json() == before
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", 0)); s.settimeout(1)
    bridge(f"p {s.getsockname()[1]}")
    _, addr = s.recvfrom(4096)
    good = f"LNCHOICE\ntoken={TOKEN}\nrev=64\ngoal=1\nonly=9\nkinds=1ff\nskips=\n"
    for bad in (good.replace(TOKEN, "b" * 64), good.replace(TOKEN, TOKEN + "a"), good.replace(TOKEN, "a"), good.replace("only=9", "only=10"),
                good.replace("rev=64\n", ""), good.replace("rev=64", "rev=1"), "LNCH" + "\0" * 40, "LNWANT\ntoken=x\n", "ZNPAIR\n" + good):
        s.sendto(bad.encode(), addr)
        time.sleep(0.01)
        assert bridge(f"r {phone.port}")[0] == "22", bad
    s.sendto(good.encode(), addr); time.sleep(0.01)
    assert bridge(f"r {phone.port}")[:4] == ["100", "1", "9", "511"]
    # Voice packet relay (phone -> bridge -> overlay)
    heard_hex = "00000003" + "00000000" * 6 + "00000080"
    vgood = f"LNVOICE\ntoken={TOKEN}\nrev=4\nheard={heard_hex}\n"
    for vbad in (vgood.replace(TOKEN, "b" * 64), vgood.replace("heard=" + heard_hex, "heard=123"), "LNVWANT\ntoken=x\n"):
        s.sendto(vbad.encode(), addr)
        time.sleep(0.01)
        bridge(f"r {phone.port}")
    s.sendto(vgood.encode(), addr)
    time.sleep(0.01)
    bridge(f"r {phone.port}")
    vsock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    vsock.bind(("127.0.0.1", 0)); vsock.settimeout(1)
    bridge(f"v {vsock.getsockname()[1]}")
    import struct
    raw, _ = vsock.recvfrom(1024)
    magic, _cookie, vrev, *words = struct.unpack("<3I8I", raw)
    assert magic == 0x4d564e4c and vrev == 4 and words[0] == 3 and words[7] == 0x80, (magic, vrev, words)
    s.sendto(f"LNVWANT\ntoken={TOKEN}\n".encode(), addr)
    time.sleep(0.01)
    bridge(f"r {s.getsockname()[1]}")
    vmsg, _ = s.recvfrom(1024)
    vo = json.loads(vmsg)
    assert vo["type"] == "voices" and vo["rev"] == 4 and vo["heard"] == heard_hex and vo["tok"] == TOKEN, vo


def main() -> None:
    with tempfile.TemporaryDirectory() as d:
        tmp = Path(d)
        (tmp / "choice.inc").write_text((REPO / "bridge/bridge.c").read_text().split("/* [choice] */")[1].split("/* [/choice] */")[0])
        san = ["-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-Wall", "-Wextra", f"-I{tmp}", f"-I{REPO / 'bridge'}", f"-I{REPO / 'overlay/source'}"]
        jobs = [subprocess.Popen(["cc", *san, str(REPO / "bridge/tests/choice_harness.c"), "-o", str(tmp / "bridge")]),
                subprocess.Popen(["c++", "-std=c++20", *san, str(REPO / "overlay/tests/choice.cpp"), "-o", str(tmp / "overlay")])]
        assert not any(j.wait() for j in jobs)
        check(Choice(), tmp)
        print("server.py, bridge and overlay agree")
        if len(sys.argv) > 1:
            check(JavaChoice(sys.argv[1:]), tmp)
            print("Choice.java, bridge and overlay agree")


main()
