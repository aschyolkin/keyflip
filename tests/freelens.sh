#!/bin/bash
set -euo pipefail
[[ $KEYFLIP_TEST == isolated && $DISPLAY =~ ^:[1-9][0-9]+$ && $XDG_RUNTIME_DIR == "$HOME/run" ]]
build=${1:-build}
cc -Wall -Wextra tests/isolated-home.c -o "$HOME/isolated-home"
setxkbmap -layout us,ru -option grp:ctrl_shift_toggle
mkdir -p "$HOME/.kube" "$XDG_CONFIG_HOME"
mkdir -p "$HOME/.local/bin" "$HOME/.local/share/keyflip"
cp "$build/keyflip" "$HOME/.local/bin"
cp integrations/keyflip.zsh "$HOME/.local/share/keyflip/"
check_search() {
    local got
    got=$(gdbus call --session --dest org.keyflip.Test --object-path /Field --method org.keyflip.Test.GetClipboard)
    [[ $got == "('$1|',)" ]] || { echo "Expected $1, got $got"; exit 1; }
    echo "OK FreeLens search $1"
}
"$build/keyflip" 2>"$HOME/keyflip.log" &
app=$!
"$build/test-field" >"$HOME/field.log" 2>&1 &
field=$!
trap 'kill "$app" "$field" "${editor:-}" 2>/dev/null || true' EXIT
cat > "$HOME/.zshrc" <<'ZSH'
source "$HOME/.local/share/keyflip/keyflip.zsh"
functions[_orig]=$functions[_keyflip_receive]
_keyflip_receive() {
    _orig "$@"
    print -r -- "$BUFFER" >> "$HOME/terminal"
}
ZSH
env -i HOME="$HOME" USER="$USER" PATH=/usr/bin:/bin LANG=C.UTF-8 SHELL=/usr/bin/zsh DISPLAY="$DISPLAY" XAUTHORITY="$XAUTHORITY" XDG_RUNTIME_DIR="$XDG_RUNTIME_DIR" XDG_CONFIG_HOME="$XDG_CONFIG_HOME" XDG_DATA_HOME="$XDG_DATA_HOME" XDG_CACHE_HOME="$XDG_CACHE_HOME" DBUS_SESSION_BUS_ADDRESS="$DBUS_SESSION_BUS_ADDRESS" KUBECONFIG="$HOME/.kube/config" "$HOME/isolated-home" /usr/bin/freelens --user-data-dir="$HOME/local" --password-store=basic --disable-gpu --disable-background-networking --disable-extensions --ozone-platform=x11 >"$HOME/lens.log" 2>&1 &
editor=$!
sleep 6
if ! kill -0 "$editor" 2>/dev/null; then head -3 "$HOME/lens.log" | cut -c1-460; exit 1; fi
wid=$(xdotool search --onlyvisible --class 'freelens' |head -1)
xdotool windowfocus "$wid"
xdotool mousemove 37 135 click 1
sleep .8
xdotool mousemove 821 86 click 1
xdotool type 'test Ghbdtn'
xdotool key Pause
sleep .85
xdotool key ctrl+a ctrl+Insert
sleep .3
check_search 'test Привет'
xdotool key ctrl+Pause
sleep .75
xdotool key ctrl+a ctrl+Insert
sleep .25
check_search 'еуые Ghbdtn'
xdotool key shift+Pause
sleep .8
xdotool key ctrl+a ctrl+Insert
sleep .35
check_search 'еуые ghbdtn'
"$build/keyflip" --layout us
tail -6 "$HOME/keyflip.log"
xdotool mousemove 37 71 click 1
sleep .4
xdotool mousemove 511 689 click 1
sleep 1.4
compgen -G "$XDG_RUNTIME_DIR/keyflip-lens-*" >/dev/null
xdotool type 'echo Ghbdtn'
sleep .35
xdotool key Pause
sleep .75
xdotool key Pause
sleep .75
xdotool key shift+Pause
sleep .65
printf '%s\n' 'echo Привет' 'echo Ghbdtn' 'echo ghbdtn' | diff -u - "$HOME/terminal"
echo "OK FreeLens zsh"
xdotool mousemove 37 135 click 1
sleep .5
if compgen -G "$XDG_RUNTIME_DIR/keyflip-lens-*" >/dev/null; then exit 1; fi
echo 'OK FreeLens terminal detached'
