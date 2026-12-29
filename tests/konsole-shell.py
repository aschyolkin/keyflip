"""Simulate a remote shell on a local raw tty in the isolated Konsole test."""
import os
import sys
import tty
from pathlib import Path

if os.environ.get("KEYFLIP_TEST") != "isolated":
    sys.exit(2)

home = Path.home()
tty.setraw(0)
prompt, *words = sys.argv[1:]
for index, word in enumerate(words):
    os.write(1, f"\r\x1b[2K{prompt}{word} \b".encode())
    (home / "ready").write_text(str(index))
    if index + 1 == len(words):
        # Also catch an unexpected suffix (Enter, bracketed paste, etc.).
        (home / "unexpected").write_bytes(os.read(0, 256))
        break
    expected = b"\x7f" * len(word) + words[index + 1].encode()
    received = b""
    while len(received) < len(expected):
        received += os.read(0, 256)
    if received != expected:
        (home / "unexpected").write_bytes(received)
        break
