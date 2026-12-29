"""Check KeyFlip's manual --layout command on a private session bus."""

import argparse
import os
from pathlib import Path
import subprocess
import threading
import time

import dbus
import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib

SERVICE = "org.kde.keyboard"
INTERFACE = "org.kde.KeyboardLayouts"
PATH = "/Layouts"


class Keyboard(dbus.service.Object):
    def __init__(self, bus):
        super().__init__(dbus.service.BusName(SERVICE, bus, do_not_queue=True), PATH)
        self.layouts = [("de", "", "German"), ("ru", "", "Russian"), ("us", "", "English")]
        self.group = 0
        self.writes = []
        self.apply = True

    @dbus.service.method(INTERFACE, out_signature="a(sss)")
    def getLayoutsList(self):
        return self.layouts

    @dbus.service.method(INTERFACE, out_signature="u")
    def getLayout(self):
        return self.group

    @dbus.service.method(INTERFACE, in_signature="u", out_signature="b")
    def setLayout(self, group):
        self.writes.append(group)
        if self.apply:
            self.group = group
        return True


def switch(binary, layout, expected=0):
    result = subprocess.run([binary, "--layout", layout], timeout=5)
    if result.returncode != expected:
        raise AssertionError(f"--layout {layout}: expected exit {expected}, got {result.returncode}")


def check_layouts(binary, keyboard):
    ids = [row[0] for row in keyboard.getLayoutsList()]
    if ids != ["de", "ru", "us"]:
        raise AssertionError(f"Unexpected layouts: {ids}")
    for layout in ("us", "ru", "ru", "us"):
        switch(binary, layout)
        group = keyboard.getLayout()
        if ids[group] != layout:
            raise AssertionError(f"--layout {layout}: got group {group} ({ids[group]})")
    switch(binary, "de", 2)


def check_mock(binary):
    DBusGMainLoop(set_as_default=True)
    keyboard = Keyboard(dbus.SessionBus())
    loop = GLib.MainLoop()
    thread = threading.Thread(target=loop.run, daemon=True)
    thread.start()
    try:
        check_layouts(binary, keyboard)
        if keyboard.writes != [2, 1, 2]:
            raise AssertionError(f"Unexpected setLayout calls: {keyboard.writes}")
        # Success from setLayout alone does not confirm the layout changed.
        keyboard.apply = False
        switch(binary, "ru", 3)
        keyboard.layouts = keyboard.layouts[2:]
        keyboard.group = 0
        switch(binary, "ru", 3)
        if keyboard.writes != [2, 1, 2, 1]:
            raise AssertionError(f"Unexpected setLayout calls: {keyboard.writes}")
    finally:
        loop.quit()
        thread.join(timeout=2)


def check_kwin(binary):
    subprocess.run(["kwin_wayland", "--version"], check=True, timeout=5)
    bus = dbus.SessionBus()
    socket = Path(os.environ["XDG_RUNTIME_DIR"]) / "wayland-keyflip"
    with subprocess.Popen(["kwin_wayland", "--virtual", "--socket", socket.name]) as kwin:
        try:
            deadline = time.monotonic() + 15
            while not (socket.is_socket() and bus.name_has_owner(SERVICE)):
                if kwin.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError(f"KWin did not become ready (exit {kwin.returncode})")
                time.sleep(0.1)
            os.environ["WAYLAND_DISPLAY"] = socket.name
            keyboard = dbus.Interface(bus.get_object(SERVICE, PATH), INTERFACE)
            check_layouts(binary, keyboard)
            # Start in US. Only an explicit --switch should change KWin's layout.
            for flags, group in [([], 2), (["--switch"], 1)]:
                output = subprocess.check_output(
                    [binary, "--filter", "word", *flags], input=b"Ghbdtn", timeout=5
                )
                if output != "Привет".encode() or keyboard.getLayout() != group:
                    raise AssertionError(f"Manual correction failed with flags {flags}: {output!r}")
        finally:
            kwin.terminate()
            try:
                kwin.wait(timeout=5)
            except subprocess.TimeoutExpired:
                kwin.kill()


if __name__ == "__main__":
    if os.getenv("KEYFLIP_TEST") != "isolated" or "DISPLAY" in os.environ:
        raise SystemExit("Use tests/wayland.sh")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary")
    parser.add_argument("--kwin", action="store_true")
    args = parser.parse_args()
    if args.kwin:
        check_kwin(args.binary)
    else:
        check_mock(args.binary)
    print("OK --layout", "KWin Wayland" if args.kwin else "mock org.kde.keyboard")
