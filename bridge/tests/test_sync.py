#!/usr/bin/env python3
"""Every finished save must reach the phone, whatever happens on the way (Mac only)."""
import re
import socket
import subprocess
import sys
import tempfile
import threading
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.path[:0] = [str(REPO / "server"), str(REPO / "server" / "tests"), str(REPO / "overlay" / "tools")]
import build_chests  # noqa: E402
import build_koroks  # noqa: E402
import build_quests  # noqa: E402
import save_parser as sp  # noqa: E402
from test_parser import build_synthetic_save  # noqa: E402


def save(playtime: int) -> bytes:
    """About as long as a real one, and different from start to end each time."""
    raw = build_synthetic_save([(1, 1)] * 200 + [(sp.PLAYTIME_HASH, playtime)], [11, 22], (1.0, 2.0, 3.0))
    return raw + playtime.to_bytes(4, "little") * 650_000


class Phone:
    """mode: ok, refuse (400), cut (hangs up halfway), hold (stops reading until `go` is set)"""

    def __init__(self) -> None:
        self.s = socket.create_server(("127.0.0.1", 0))
        self.port = self.s.getsockname()[1]
        self.mode, self.got, self.tries = "ok", [], 0
        self.started, self.go = threading.Event(), threading.Event()
        threading.Thread(target=self.run, daemon=True).start()

    def run(self) -> None:
        while True:
            c, _ = self.s.accept()
            self.tries += 1
            with c, c.makefile("rb") as f:
                head = b""
                while not head.endswith(b"\r\n\r\n"):
                    head += f.readline()
                size = int(re.search(rb"Content-Length: (\d+)", head)[1])
                name = re.search(rb"X-Filename: (\S+)", head)[1].decode()
                assert b"X-Bridge-Token: test\r\n" in head
                body = f.read(size // 2)
                if self.mode == "cut":
                    continue
                if self.mode == "hold":
                    self.started.set()
                    self.go.wait(10)
                body += f.read(size - len(body))
                if self.mode == "refuse":
                    c.sendall(b"HTTP/1.1 400 Bad Request\r\n\r\n")
                    continue
                self.got.append((name, body))
                c.sendall(b"HTTP/1.1 200 OK\r\n\r\n{}")


def main() -> None:
    with tempfile.TemporaryDirectory() as d:
        tmp = Path(d)
        src = (REPO / "bridge" / "bridge.c").read_text()
        for part, file in (("net", "net"), ("save-scan", "save_scan"), ("spool", "spool")):
            (tmp / f"{file}.inc").write_text(src.split(f"/* [{part}] */")[1].split(f"/* [/{part}] */")[0])
        (tmp / "mod_flags.h").write_text(build_chests.flags_header(*build_chests.load()))
        (tmp / "quest_flags.h").write_text(build_quests.flags_header(build_quests.load()[0]))
        (tmp / "korok_flags.h").write_text(build_koroks.flags_header(*build_koroks.load()))
        subprocess.run(["cc", "-g", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                        f"-I{tmp}", f"-I{REPO / 'bridge'}", str(HERE / "sync_harness.c"), "-o", str(tmp / "sync")], check=True)
        mount, sd = tmp / "mount", tmp / "sd"
        slot = mount / "01" / "slot_03"
        slot.mkdir(parents=True)
        (mount / "slot_00").mkdir()
        sd.mkdir()
        phone = Phone()
        p = subprocess.Popen([tmp / "sync", mount, sd, str(phone.port)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)

        flushes: dict[str, int] = {}

        def do(cmd: str) -> bool:
            p.stdin.write(cmd + "\n")
            p.stdin.flush()
            out = p.stdout.readline()
            flushes[cmd] = int(re.search(r"flushes=(\d+)", out)[1])
            assert cmd == "start" or phone.mode == "hold" or out.endswith("open=0\n"), (cmd, out)
            return "waiting=1" in out

        def write(playtime: int, where: Path = slot) -> bytes:
            raw = save(playtime)
            (where / "progress.sav").write_bytes(raw)
            return raw

        name = "live_slot_03_save2_progress.sav"
        write(50, mount / "slot_00")
        first = write(100)
        assert do("commit") and flushes["commit"] == 1, "the game waits for each of these"
        assert not do("step 0")
        assert phone.got == [(name, first)]
        assert not do("commit") and not do("step 60") and phone.tries == 1
        print("ok a finished save is sent once, from the slot in use, and stored in one go")

        phone.mode = "cut"
        second = write(200)
        assert do("commit") and do("step 0") and phone.tries == 2
        assert do("step 0") and phone.tries == 2, "tried again at once"
        phone.mode = "refuse"
        assert do("step 2") and phone.tries == 3
        for _ in range(6):
            assert do("step 30")
        assert phone.tries == 9 and len(phone.got) == 1
        phone.mode = "ok"
        assert not do("step 30") and phone.got[-1] == (name, second)
        print("ok a save that was cut off or refused is sent again until it arrives")

        write(300)
        phone.mode = "refuse"
        assert do("commit") and do("step 0")
        third = write(400)
        phone.mode = "ok"
        assert do("commit") and not do("step 30")
        assert [b for _, b in phone.got] == [first, second, third]
        print("ok after a while without the phone, only the newest save is sent")

        phone.mode = "hold"
        fourth = write(500)
        do("commit")
        do("start")
        assert phone.started.wait(10)
        for t in (600, 700):  # two more saves while the first of the three is on its way
            fifth = write(t)
            do("commit")
        phone.mode = "ok"
        phone.go.set()
        assert do("join") and not do("step 0")
        assert [b for _, b in phone.got[-2:]] == [fourth, fifth]
        print("ok saving again during an upload spoils neither save")

        assert not do("step 0")
        do("pair")
        assert not do("step 0") and phone.got[-1] == (name, fifth) and len(phone.got) == 6
        print("ok a newly paired phone gets the last save")

        (mount / "slot_00" / "progress.sav").write_bytes(save(60))
        assert do("commit") and not do("step 0") and phone.got[-1] == ("live_slot_00_save1_progress.sav", save(60))
        print("ok changing to a playthrough with less playtime is noticed")

        write(800)
        do("full")
        assert not do("commit") and not do("step 0") and len(phone.got) == 7
        do("room")
        assert do("commit") and not do("step 0") and phone.got[-1] == (name, save(800))
        print("ok a full SD card spoils nothing, and the save is sent once there is space")

        do("unpair")
        copies = [f.stat().st_mtime_ns for f in sorted(sd.iterdir())]
        write(900)
        assert not do("commit") and flushes["commit"] == 0 and not do("step 0")
        assert [f.stat().st_mtime_ns for f in sorted(sd.iterdir())] == copies
        do("pair")
        do("step 0")
        last = write(1000)
        assert do("commit") and not do("step 0") and phone.got[-1] == (name, last)
        print("ok without a phone nothing is copied; the first save after pairing is sent")
        p.stdin.close()
        assert p.wait(10) == 0


if __name__ == "__main__":
    main()
