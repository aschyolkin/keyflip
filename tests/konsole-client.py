"""Minimal Konsole prompt fixture. Only run via the isolated KDE test."""
import os
import sys
import tty
from pathlib import Path

home = Path.home()
if os.environ.get("KEYFLIP_TEST") != "isolated":
    sys.exit(2)
tty.setraw(0)
marker = sys.argv[1]
ready = home / "ready"
words = ("Ghbdtn", "Привет", "Ghbdtn", "ghbdtn")
for index, word in enumerate(words):
    os.write(1, f"\r\x1b[2K{marker}test {word} ".encode() + b"\b")
    ready.write_text(str(index))
    if index == len(words) - 1:
        os.read(0, 1)
        break
    received = b""
    while not received.endswith(b"\x1b[201~"):
        received += os.read(0, 256)
        (home / "received").write_bytes(received)
    expected = b"\x7f" * len(word) + b"\x1b[200~" + words[index + 1].encode() + b"\x1b[201~"
    assert received == expected
