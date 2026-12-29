"""Verify the exact ARGB images supplied to the tray, without a desktop icon cache."""
import os
import sys
import time

import dbus

COLORS = {
    "keyflip": ("127bc9", "007a74"),
    "keyflip-dark": ("4dc6ff", "4be3cb"),
    "keyflip-paused": ("232a32",),
    "keyflip-paused-dark": ("ecf1f6",),
}


def check_icon(bus, name):
    tray = bus.get_object("org.keyflip.KeyFlip", "/StatusNotifierItem", introspect=False)
    props = dbus.Interface(tray, "org.freedesktop.DBus.Properties")
    data = props.GetAll("org.kde.StatusNotifierItem", byte_arrays=True)
    assert data["IconName"] == "", "Plasma can prefer a missing theme icon"
    images = data["IconPixmap"]
    assert images.signature == "(iiay)", images.signature
    assert {w for w, _, _ in images} == {16, 22, 24, 32, 48, 64}
    for w, h, raw in images:
        assert w == h and len(raw) == 4 * w * h
        assert raw[0] == 0, "Expected a transparent corner"
        pixels = {raw[i:i+4] for i in range(0, len(raw), 4)}
        for rgb in COLORS[name]:
            assert bytes.fromhex("ff" + rgb) in pixels, f"Missing {rgb} at {w}px for {name}"


if __name__ == "__main__":
    if os.getenv("KEYFLIP_TEST") != "isolated":
        raise SystemExit("Use tests/run-x11.sh")
    bus = dbus.SessionBus()
    for attempt in range(50):
        try:
            check_icon(bus, sys.argv[1])
            print("OK", sys.argv[1])
            break
        except (dbus.DBusException, AssertionError, KeyError):
            if attempt == 49:
                raise
            time.sleep(0.1)
