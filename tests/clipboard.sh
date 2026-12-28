#!/bin/bash
set -euo pipefail
[[ $KEYFLIP_TEST == isolated && $DISPLAY =~ ^:[1-9][0-9]+$ && $XDG_RUNTIME_DIR == "$HOME/run" ]]
build=${1:-build}
setxkbmap -layout us,ru -option grp:ctrl_shift_toggle
klipper >"$HOME/klipper.log" 2>&1 &
klipper_pid=$!
"$build/test-field" 2>"$HOME/field.log" &
field=$!
"$build/keyflip" &
app=$!
trap 'kill "$app" "$klipper_pid" "$field" "${editor:-}" 2>/dev/null || true; wait "${editor:-}" 2>/dev/null || true' EXIT
cat >"$HOME/sample.html" <<'HTML'
<!DOCTYPE html><meta charset="utf-8"><title>Clipboard test</title>
<input autofocus value="clipboard-sentinel"><input id="edit" value="test Ghbdtn">
<script>
setInterval(() => {
    document.title = "Clipboard test|" + edit.value + "|" + edit.value.slice(edit.selectionStart,edit.selectionEnd) + "|";
}, 40);
</script>
HTML
env -u LD_LIBRARY_PATH -u QT_PLUGIN_PATH /usr/bin/google-chrome --user-data-dir="$HOME/localchrome" --no-first-run --no-default-browser-check --disable-background-networking --disable-sync --password-store=basic --disable-gpu --disable-extensions --ozone-platform=x11 "file://$HOME/sample.html" >"$HOME/log" 2>&1 &
editor=$!
wid=$(timeout 15 xdotool search --sync --onlyvisible --name 'Clipboard test' |head -1)
xdotool windowfocus "$wid"
sleep 1
kill -0 "$klipper_pid"
check_clipboard() {
    local got
    got=$(gdbus call --session --dest org.keyflip.Test --object-path /Field --method org.keyflip.Test.GetClipboard)
    echo "Clipboard $got"
    [[ $got == "('clipboard-sentinel|',)" ]]
}
xdotool key ctrl+a ctrl+c
sleep .25
xdotool key Tab ctrl+End
sleep .4
check_clipboard
/usr/bin/python3 - <<'PY'
import gi
gi.require_version("Gtk","3.0")
from gi.repository import Gtk,Gdk
ok, targets=Gtk.Clipboard.get(Gdk.SELECTION_CLIPBOARD).wait_for_targets()
formats=[x.name() for x in targets]
print("Chrome clipboard formats",formats)
assert 'chromium/x-source-url' in formats
PY
check() {
    xdotool key "$1"
    sleep 1
    local got
    got=$(xdotool getwindowname "$wid")
    echo "$1 $got"
    [[ $got == "Clipboard test|$2|$3| - "* ]]
    check_clipboard
}
check Pause 'test Привет' ''
check Pause 'test Ghbdtn' ''
xdotool key ctrl+a
check ctrl+Pause 'еуые Привет' 'еуые Привет'
check shift+Pause 'еуые привет' 'еуые привет'
"$build/keyflip" --layout us
xdotool key shift+Tab ctrl+a ctrl+c
sleep .3
check_clipboard
bash tests/writer.sh "$build" shared
check_clipboard
