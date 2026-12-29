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
# Exercise selection on a nonzero row, with identical text in the output.
os.write(1, b"test vbh Ghbdtn\r\n")
# Visible draft and the half-open range to replace at each step.
steps = [
    ("test vbh Ghbdtn", 9, 15),
    ("test vbh Привет", 9, 15),
    ("test vbh Ghbdtn", 9, 15),
    ("test vbh ghbdtn", 0, 8),
]
if Path(sys.executable).name == "codex" or Path(__file__).name == "openclaude":
    steps += [
        ("еуые мир ghbdtn", 0, 8),
        ("test vbh ghbdtn", 9, 15),
        ("test vbh привет", 9, 15),
        ("test vbh ghbdtn", 9, 15),
        ("test vbh привет", 0, 0),
    ]

for index, (line, start, end) in enumerate(steps):
    os.write(1, f"\r\x1b[2K{marker}{line} \b".encode())
    if index == 7 and Path(sys.executable).name == "codex":
        # Codex owns PRIMARY itself in alternate-screen mode. Konsole sees
        # no selection, and the client expects a paste without any DEL.
        import tkinter

        root = tkinter.Tk()
        root.withdraw()
        root.selection_handle(lambda start, size: "ghbdtn", type="UTF8_STRING")
        root.selection_own()
        root.createfilehandler(0, tkinter.READABLE, lambda *_: root.quit())
        root.update()
    ready.write_text(str(index))
    if index == len(steps) - 1:
        (home / "received").write_bytes(os.read(0, 256))
        break
    replacement = steps[index + 1][0][start:end]
    trailing = len(line) - end
    expected = (b"\x1b[D" * trailing + b"\x7f" * (end - start) + b"\x1b[200~"
                + replacement.encode() + b"\x1b[201~" + b"\x1b[C" * trailing)
    if index == 7 and Path(sys.executable).name == "codex":
        expected = b"\x1b[200~" + replacement.encode() + b"\x1b[201~"
        root.mainloop()
    received = b""
    while len(received) < len(expected):
        received += os.read(0, 256)
        (home / "received").write_bytes(received)
    assert received == expected
