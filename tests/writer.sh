#!/bin/bash
set -euo pipefail
if [[ ${KEYFLIP_TEST:-} != isolated || ! ${DISPLAY:-} =~ ^:[1-9][0-9]+$ ||
      ${XDG_RUNTIME_DIR:-} != "$HOME/run" ]]; then
    echo "Use tests/run-x11.sh" >&2
    exit 2
fi
build=${1:-build}
setxkbmap -layout us,ru -option grp:ctrl_shift_toggle
if [[ ${2:-} != shared ]]; then
    "$build/keyflip" &
    app=$!
fi
trap 'kill "${app:-}" "${editor:-}" 2>/dev/null || true' EXIT

profile=$HOME/writer
mkdir -p "$profile/user"
cat > "$profile/user/registrymodifications.xcu" <<'XML'
<oor:items xmlns:oor="http://openoffice.org/2001/registry">
  <item oor:path="/org.openoffice.Office.Common/Misc">
    <prop oor:name="ShowTipOfTheDay" oor:op="fuse"><value>false</value></prop>
  </item>
</oor:items>
XML
pipe="keyflip-${HOME##*/}"
libreoffice "-env:UserInstallation=file://$profile" "--accept=pipe,name=$pipe;urp;" \
    --norestore --nologo --writer >"$HOME/writer.log" 2>&1 &
editor=$!
if ! wid=$(timeout 20 xdotool search --sync --onlyvisible --name 'LibreOffice Writer' | head -1); then
    tail -10 "$HOME/writer.log" >&2
    exit 1
fi
xdotool windowfocus "$wid"

# Inspect the live document through UNO without using the clipboard or changing focus.
timeout 35 /usr/bin/python3 - "$pipe" "$build" "${2:-}" <<'PY'
import subprocess
import sys
import time

import uno
from com.sun.star.connection import NoConnectException

pipe, build, mode = sys.argv[1:]
local = uno.getComponentContext()
resolver = local.ServiceManager.createInstanceWithContext("com.sun.star.bridge.UnoUrlResolver", local)
for attempt in range(100):
    try:
        ctx = resolver.resolve(f"uno:pipe,name={pipe};urp;StarOffice.ComponentContext")
        break
    except NoConnectException:
        time.sleep(0.05)
else:
    sys.exit("Writer UNO connection timed out")
desktop = ctx.ServiceManager.createInstanceWithContext("com.sun.star.frame.Desktop", ctx)
for attempt in range(100):
    doc = desktop.getCurrentComponent()
    if doc and doc.supportsService("com.sun.star.text.TextDocument"):
        break
    time.sleep(0.05)
else:
    sys.exit("Writer document did not open")
cursor = doc.CurrentController.ViewCursor
failures = 0


def check(key, text, selection, group):
    global failures
    time.sleep(0.2 if key == "setup" else 1.2)
    layout = int(subprocess.check_output([build + "/test-field", "--group"]))
    got = doc.Text.String, cursor.String, layout
    print(f"Writer {key} {got!r}", flush=True)
    if got != (text, selection, group):
        print(f"Expected {(text, selection, group)!r}", flush=True)
        failures += 1


def prepare(word, selected=False, layout="us"):
    subprocess.run([build + "/keyflip", "--layout", layout], check=True)
    text = "test " + word
    doc.Text.String = text
    cursor.gotoEnd(False)
    if selected:
        cursor.goLeft(len(word), True)
    check("setup", text, word if selected else "", int(layout == "ru"))


def press(key, *expected):
    subprocess.run(["xdotool", "key", key], check=True)
    check(key, *expected)


prepare("Ghbdtn")
press("Pause", "test Привет", "", 1)
press("Pause", "test Ghbdtn", "", 0)
prepare("Привет", layout="ru")
press("Pause", "test Ghbdtn", "", 0)
prepare("Ghbdtn")
press("ctrl+Pause", "test Ghbdtn", "", 0)
prepare("Ghbdtn", selected=True)
press("ctrl+Pause", "test Привет", "Привет", 1)
prepare("Привет", selected=True, layout="ru")
press("shift+Pause", "test привет", "привет", 1)
prepare("Ghbdtn")
press("shift+Pause", "test ghbdtn", "", 0)

if not failures and mode != "shared":
    # Feed the next conversion native Writer clipboard data including XML.
    prepare("Ghbdtn", selected=True)
    subprocess.run(["xdotool", "key", "ctrl+c"], check=True)
    time.sleep(0.25)
    cursor.gotoEnd(False)
    press("Pause", "test Привет", "", 1)

doc.setModified(False)
doc.close(True)
sys.exit(failures)
PY
