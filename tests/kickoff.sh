#!/bin/bash
set -euo pipefail
[[ $KEYFLIP_TEST == isolated && $DISPLAY =~ ^:[1-9][0-9]+$ && $XDG_RUNTIME_DIR == "$HOME/run" ]]
build=${1:-build}
export QT_QUICK_BACKEND=software KWIN_COMPOSE=N KDE_FULL_SESSION=true KDE_SESSION_VERSION=5 XDG_CURRENT_DESKTOP=KDE
unset KDE_SESSION_UID DESKTOP_STARTUP_ID
mkdir -p "$XDG_CONFIG_HOME"
cc -Wall -Wextra tests/isolated-home.c -o "$HOME/isolated-home"
setxkbmap -layout us,ru -option grp:ctrl_shift_toggle
"$HOME/isolated-home" /usr/bin/kwin_x11 --no-kactivities >"$HOME/kwin.log" 2>&1 &
wm=$!
trap 'kill "$wm" "${app:-}" "${field:-}" "${shell:-}" 2>/dev/null || true' EXIT
sleep 1
if ! kill -0 "$wm" 2>/dev/null; then head -5 "$HOME/kwin.log"; exit 1; fi
bridge=()
if [[ $2 == kickoff-no-atspi ]]; then
    bridge=(-u QT_LINUX_ACCESSIBILITY_ALWAYS_ON QT_ACCESSIBILITY=0 NO_AT_BRIDGE=1 "AT_SPI_BUS_ADDRESS=unix:path=$HOME/disabled")
fi
env "${bridge[@]}" "$HOME/isolated-home" /usr/bin/plasmashell >"$HOME/shell.log" 2>&1 &
shell=$!
sleep 5
grep -q '^plugin=org.kde.plasma.kickoff$' "$XDG_CONFIG_HOME/plasma-org.kde.plasma.desktop-appletsrc"
"$build/test-field" 2>"$HOME/field.log" &
field=$!
"$build/keyflip" 2>"$HOME/keyflip.log" &
app=$!
sleep 1.2
xdotool mousemove 22 746 click 1
sleep .7
wid=$(xdotool getwindowfocus)
xprop -id "$wid" WM_CLASS | grep -q '"plasmashell"'
xprop -id "$wid" _NET_WM_WINDOW_TYPE | grep -q '_KDE_NET_WM_WINDOW_TYPE_APPLET_POPUP'
invoke() { gdbus call --session --dest org.keyflip.Test --object-path /Field --method "org.keyflip.Test.$@"; }
press() {
    [[ $(xdotool getwindowfocus) == "$wid" ]]
    invoke SetClipboard false >/dev/null
    xdotool key "$1"
    sleep .8
    [[ $(invoke GetClipboard) == "('sentinel|',)" ]]
    [[ $("$build/test-field" --group) == "$2" ]] || { tail -5 "$HOME/keyflip.log"; exit 1; }
    echo "OK $1 group $2"
}
check_text() {
    local got
    xdotool key ctrl+a ctrl+Insert
    sleep .2
    got=$(invoke GetClipboard)
    [[ $got == "('$1|',)" ]] || { echo "Expected $1, got $got"; exit 1; }
    echo "OK $1"
    xdotool key End
    sleep .15
}

xdotool type 'test Ghbdtn'
sleep .45
press Pause 1
check_text 'test Привет'
press Pause 0
press Pause 1
press Pause 0
check_text 'test Ghbdtn'
xdotool key ctrl+a
press ctrl+Pause 1
xdotool key ctrl+Insert
sleep .2
[[ $(invoke GetClipboard) == "('еуые Привет|',)" ]]
press shift+Pause 1
check_text 'еуые привет'
