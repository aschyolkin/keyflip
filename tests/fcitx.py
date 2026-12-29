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


ic.SetCapability(1 << 6)
ic.FocusIn()
ic.SetSurroundingText("ghbdtn", 6, 6)
assert module.Edit("word", False, True, True) == "unavailable"
assert bus.request_name("org.keyflip.KeyFlip") == 1
module.Listen(True)
for _ in range(5):
    check("ghbdtnб", "привет,", False)
    check("привет,", "ghbdtnб", True)
ic.SetSurroundingText("abc", 3, 0)
assert module.Edit("case", False, True, True) == "case"
expect(["ABC"])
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
ic.FocusOut()
assert module.Edit("word", False, True, True) == "unavailable"
expect([])
print("Fcitx5 OK: caller, ten swaps, selection, protected fields, Shift, focus")
