"""Drag a Konsole selection over the isolated client fixture."""
import os
import subprocess
import sys
import time
from pathlib import Path

import gi

gi.require_version("Atspi", "2.0")
from gi.repository import Atspi

if os.environ.get("KEYFLIP_TEST") != "isolated":
    raise SystemExit(2)


def terminal(node):
    if node.get_role() == Atspi.Role.TERMINAL:
        return node
    for index in range(node.get_child_count()):
        if child := terminal(node.get_child_at_index(index)):
            return child


Atspi.init()
view = terminal(Atspi.get_desktop(0))
area = view.get_extents(Atspi.CoordType.SCREEN)
# Konsole 23.08 returns cell positions relative to the terminal widget.
cell = view.get_character_extents(view.get_caret_offset(), Atspi.CoordType.SCREEN)
home = Path.home()


def check(start, end, step, row=0):
    x = area.x + cell.width // 4
    y = area.y + cell.y + row * cell.height + cell.height // 2
    (home / "received").write_bytes(b"")
    subprocess.run(["xdotool", "mousemove", str(x + start * cell.width), str(y),
                    "mousedown", "1", "sleep", "0.1",
                    "mousemove", str(x + end * cell.width), str(y),
                    "sleep", "0.1", "mouseup", "1"], check=True)
    assert view.get_n_selections() == 1
    subprocess.run(["xdotool", "key", "ctrl+Pause"], check=True)
    time.sleep(0.7)
    assert (home / "ready").read_text() == str(step)
    if step == 3:
        assert not (home / "received").read_bytes()


check(0, 8, 3, row=-1)  # Output, even though the text matches.
check(0, 10, 3)          # Includes the prompt.
check(2, 10, 4)          # Only "test vbh", leaving " ghbdtn" intact.
check(10, 2, 5)          # Reverse drag, Cyrillic text.
check(11, 17, 6)         # Ends exactly at the caret.
check(23, 11, 7)         # Drag through the blank padding.
if sys.argv[1] == "codex":
    assert view.get_n_selections() == 0
    subprocess.run(["xdotool", "key", "ctrl+Pause"], check=True)
    time.sleep(0.7)
    assert (home / "ready").read_text() == "8"
else:
    check(11, 23, 8)
