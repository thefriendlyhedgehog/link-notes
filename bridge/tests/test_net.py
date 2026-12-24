#!/usr/bin/env python3
"""The bridge must never keep the game waiting long for a phone that is gone or does not answer (Mac only)."""
import socket
import subprocess
import tempfile
import threading
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent


def server(reply: bytes | None) -> int:
    s = socket.create_server(("127.0.0.1", 0))
    keep = []

    def run() -> None:
        while True:
            c, _ = s.accept()
            keep.append(c)
            if reply is not None:
                c.recv(4096)
                c.sendall(reply)
                c.close()

    threading.Thread(target=run, daemon=True).start()
    return s.getsockname()[1]


with tempfile.TemporaryDirectory() as tmp:
    src = (HERE.parent / "bridge.c").read_text()
    (Path(tmp) / "net.inc").write_text(src.split("/* [net] */")[1].split("/* [/net] */")[0])
    exe = Path(tmp) / "net"
    subprocess.run(["cc", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", f"-I{tmp}",
                    str(HERE / "net_harness.c"), "-o", str(exe)], check=True)

    def ask(host: str, port: int) -> tuple[int, int, float, str]:
        out = subprocess.run([exe, host, str(port)], check=True, capture_output=True, text=True, timeout=30).stdout
        r, fails, secs, body = (out.rstrip("\n") + " ").split(" ", 3)
        return int(r), int(fails), float(secs), body.strip()

    closed = socket.socket()
    closed.bind(("127.0.0.1", 0))
    closed_port = closed.getsockname()[1]
    closed.close()
    with ThreadPoolExecutor() as pool:
        good = pool.submit(ask, "127.0.0.1", server(b"HTTP/1.1 200 OK\r\n\r\nhello"))
        gone = pool.submit(ask, "192.0.2.1", 8765)  # an address kept free for examples: nobody answers
        refused = pool.submit(ask, "127.0.0.1", closed_port)
        silent = pool.submit(ask, "127.0.0.1", server(None))
        print("good", good.result(), "gone", gone.result(), "refused", refused.result(), "silent", silent.result())
        assert good.result()[0] == 5 and good.result()[1] == 0 and good.result()[3] == "hello"
        assert gone.result()[:2] == (-1, 1) and gone.result()[2] < 2
        assert refused.result()[:2] == (-1, 1) and refused.result()[2] < 1
        assert silent.result()[0] == -1 and 4 < silent.result()[2] < 7
print("ok a missing or silent phone does not hold up the game")
