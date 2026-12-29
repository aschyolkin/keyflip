"""Exercise the installed module against a real, isolated Fcitx5 daemon."""
import os
import time
import dbus
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib

if os.getenv("KEYFLIP_TEST") != "isolated":
    raise SystemExit("Use tests/fcitx.sh")
DBusGMainLoop(set_as_default=True)
bus = dbus.SessionBus()
for _ in range(100):
    if bus.name_has_owner("org.keyflip.Input") and bus.name_has_owner("org.fcitx.Fcitx5"):
        break
    time.sleep(0.05)
module = dbus.Interface(bus.get_object("org.keyflip.Input", "/Input"), "org.keyflip.Input")
im = dbus.Interface(bus.get_object("org.fcitx.Fcitx5", "/org/freedesktop/portal/inputmethod"),
                    "org.fcitx.Fcitx.InputMethod1")
path, _ = im.CreateInputContext([("program", "keyflip-test")])
ic = dbus.Interface(bus.get_object("org.fcitx.Fcitx5", path), "org.fcitx.Fcitx.InputContext1")
events = []
ic.connect_to_signal("DeleteSurroundingText", lambda pos, length: events.append((pos, length)))
ic.connect_to_signal("CommitString", lambda text: events.append(str(text)))
ic.connect_to_signal("ForwardKey", lambda key, state, release: events.append((key, state, release)))
module.connect_to_signal("DoubleShift", lambda: events.append("tap"))


def expect(want):
    context = GLib.MainContext.default()
    for _ in range(20):
        while context.pending():
            context.iteration(False)
        if events == want and want:
            break
        time.sleep(0.005)
    assert events == want, (events, want)
    events.clear()


def check(word, output, ru):
    text = "😀 " + word + " tail"
    ic.SetSurroundingText(text, len(word) + 2, len(word) + 2)
    assert module.Edit("word", ru, True, True) == ("us" if ru else "ru")
    expect([(-len(word), len(word)), output])


def key(sym, state=0):
    ic.ProcessKeyEvent(sym, 0, state, False, 0)
    ic.ProcessKeyEvent(sym, 0, state, True, 0)


def type_word(word="ghbdtn"):
    for char in word:
        key(ord(char))


def swap_selection():
    ic.SetSurroundingText("😀 ghbdtn tail", 2, 8)
    assert module.Edit("selection", False, True, True) == "ru"
    expect(["привет"])


ic.SetCapability(1 << 6)
ic.FocusIn()
ic.SetSurroundingText("ghbdtn", 6, 6)
assert module.Edit("word", False, True, True) == "unavailable"
assert module.Program() == ""
assert module.Version() == 4
assert bus.request_name("org.keyflip.KeyFlip") == 1
assert module.Program() == "keyflip-test"
module.Configure(False, True, [])
module.Listen(True)
for _ in range(5):
    check("ghbdtnб", "привет,", False)
    check("привет,", "ghbdtnб", True)
ic.SetSurroundingText("abc", 3, 0)
assert module.Edit("case", False, True, True) == "case"
expect(["ABC"])
ic.SetSurroundingText("Привет", 6, 0)
assert module.Edit("translit", False, True, True) == "case"
expect(["Privet"])
ic.SetSurroundingText("Привет", 6, 6)
assert module.Edit("translit", False, True, True) == "skip"
expect([])
ic.SetSurroundingText("😀 ёлка!", 6, 2)
assert module.Edit("translit", True, True, True) == "case"
expect(["yolka"])
ic.SetSurroundingText("😀 yolka!", 7, 7)
assert module.Edit("selection", False, True, True) == "skip"
assert module.Edit("translit", False, True, True) == "case"
expect([(-5, 5), "ёлка"])

# Reject a stale snapshot until the client reports the exact result.
ic.SetSurroundingText("abc", 3, 0)
key(0xffe9)  # Alt alone must not erase a verified selection snapshot.
assert module.Edit("case", False, True, True) == "case"
expect(["ABC"])
swap_selection()
assert module.Edit("selection", True, True, True) == "unavailable"
expect([])
ic.SetSurroundingText("😀 привет tail", 8, 8)
assert module.Edit("selection", True, True, True) == "us"
expect([(-6, 6), "ghbdtn"])
# Restore the previous keyboard layout even if it differed from the input.
ic.SetSurroundingText("ghbdtn", 6, 0)
assert module.Edit("selection", True, True, True) == "ru"
expect(["привет"])
ic.SetSurroundingText("привет", 6, 6)
assert module.Edit("selection", True, True, True) == "ru"
expect([(-6, 6), "ghbdtn"])
for text, pos in [("😀 привет tail", 7), ("😀 привет fail", 8), ("😀 привeт tail", 8)]:
    swap_selection()
    ic.SetSurroundingText(text, pos, pos)
    assert module.Edit("selection", True, True, True) == "skip"
    ic.SetSurroundingText("😀 привет tail", 8, 8)
    assert module.Edit("selection", True, True, True) == "skip"
    expect([])
swap_selection()
ic.FocusOut()
ic.FocusIn()
ic.SetSurroundingText("😀 привет tail", 8, 8)
assert module.Edit("selection", True, True, True) == "skip"
expect([])
module.Configure(False, False, [])
swap_selection()
ic.SetSurroundingText("😀 привет tail", 8, 8)
assert module.Edit("selection", True, True, True) == "skip"
expect([])

for action in (ic.Reset, lambda: key(0xff51), lambda: (ic.FocusOut(), ic.FocusIn())):
    ic.SetSurroundingText("ghbdtn", 6, 0)
    action()
    assert module.Edit("selection", False, True, True) == "unavailable"
    expect([])

# A byte-limited edge can be clipped even below 4000 bytes due to UTF-8.
for length in (3994, 3999, 4000):
    ic.SetSurroundingText("g" * length, 0, length)
    for op in ("case", "selection", "translit"):
        assert module.Edit(op, False, True, True) == "unsafe"
    expect([])
# Complete D-Bus input. The first 3900-byte boundary bisects a Cyrillic letter.
text = " " + "g" * 2500 + "😀"
ic.SetSurroundingText(text, len(text), 0)
assert module.Edit("selection", False, True, True) == "ru"
expect([" " + "п" * 1949, "п" * 551 + "😀"])
text = "я" * 5000
ic.SetSurroundingText(text, 0, len(text))
assert module.Edit("case", True, True, True) == "case"
expect(["Я" * 1950, "Я" * 1950, "Я" * 1100])
# Oversized output cannot cause a delete or a partial commit.
text = "щ" * (1024 * 256 + 1)
ic.SetSurroundingText(text, 0, len(text))
assert module.Edit("translit", True, True, True) == "unsafe"
expect([])

module.Configure(True, True, ["KeyFlip-Test.desktop"])
ic.SetSurroundingText("ghbdtn", 6, 6)
assert module.Edit("word", False, True, True) == "unavailable"
expect([])
module.Configure(False, True, [])
for flag in (1 << 3, 1 << 36, 1 << 32):
    ic.SetCapability((1 << 6) | flag)
    ic.SetSurroundingText("test", 4, 4)
    assert module.Edit("word", False, True, True) == "unavailable"
    expect([])
ic.SetCapability(1 << 6)
for modifiers in (4, 0):
    for _ in range(2):
        ic.ProcessKeyEvent(0xffe1, 50, modifiers, False, 0)
        ic.ProcessKeyEvent(0xffe1, 50, modifiers | 1, True, 0)
    expect([] if modifiers else ["tap"])
# Only explicit opt-in permits a short, unconfirmed word without surrounding text.
module.Listen(False)
ic.SetCapability(0)
type_word()
assert module.Edit("word", False, True, True) == "unavailable"
expect([])
module.Configure(True, False, [])
type_word("foo ghbdtn")
expect([])
assert module.Edit("selection", False, True, True) == "unavailable"
assert module.Edit("word", False, True, True) == "ru"
expect([(0xff08, 0, False), (0xff08, 0, True)] * 6 + ["привет"])
assert module.Edit("word", False, True, True) == "unavailable"
expect([])
type_word("foo ghbdtx")
key(0xff08)
type_word("n   ")
key(0xff08)
assert module.Edit("word", False, True, True) == "ru"
expect([(0xff08, 0, False), (0xff08, 0, True)] * 8 + ["привет  "])
for sym in (0xffe3, 0xffe9):  # Ctrl, Alt
    type_word()
    ic.ProcessKeyEvent(sym, 0, 0, False, 0)
    assert module.Edit("word", False, True, True) == "unavailable"
    ic.ProcessKeyEvent(sym, 0, 0, True, 0)
    assert module.Edit("word", False, True, True) == "unavailable"
    expect([])
type_word()
key(0xffe3)  # Pressing and releasing Ctrl alone must invalidate blind deletion.
assert module.Edit("word", False, True, True) == "unavailable"
expect([])
type_word()
time.sleep(0.15)
ic.SetCursorRect(50, 20, 1, 16)
assert module.Edit("word", False, True, True) == "unavailable"
expect([])
for action in (ic.Reset, lambda: key(0xff51), lambda: key(ord("a"), 4),
               lambda: (ic.FocusOut(), ic.FocusIn()), lambda: module.Configure(False, False, [])):
    type_word()
    action()
    assert module.Edit("word", False, True, True) == "unavailable"
    expect([])
module.Configure(True, False, [])
type_word("g" * 66)
assert module.Edit("word", False, True, True) == "unavailable"
expect([])
key(0xff08)
type_word()
assert module.Edit("word", False, True, True) == "unavailable"
expect([])
type_word(" ghbdtn")
assert module.Edit("word", False, True, True) == "ru"
expect([(0xff08, 0, False), (0xff08, 0, True)] * 6 + ["привет"])
type_word("ghb")
time.sleep(10.2)
assert module.Edit("word", False, True, True) == "unavailable"
type_word("dtn")
assert module.Edit("word", False, True, True) == "unavailable"
expect([])
type_word(" ghbdtn")
assert module.Edit("word", False, True, True) == "ru"
expect([(0xff08, 0, False), (0xff08, 0, True)] * 6 + ["привет"])
for flag in (1 << 3, 1 << 36, 1 << 32):
    ic.SetCapability(flag)
    type_word()
    assert module.Edit("word", False, True, True) == "unavailable"
    ic.SetCapability(0)
    assert module.Edit("word", False, True, True) == "unavailable"
    expect([])
module.Configure(True, False, ["keyflip-test"])
type_word()
assert module.Edit("word", False, True, True) == "unavailable"
expect([])
module.Configure(True, False, [])
type_word()
bus.release_name("org.keyflip.KeyFlip")
assert bus.request_name("org.keyflip.KeyFlip") == 1
assert module.Edit("word", False, True, True) == "unavailable"
expect([])
ic.FocusOut()
assert module.Program() == ""
assert module.Edit("word", False, True, True) == "unavailable"
expect([])
print("Fcitx5 OK: caller, swaps, selection, undo, UTF-8, translit, manual fallback, guards")
