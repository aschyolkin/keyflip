#!/bin/bash
set -euo pipefail
[[ $KEYFLIP_TEST == isolated && $DISPLAY =~ ^:[1-9][0-9]+$ ]]
build=${1:-build}
export ZDOTDIR="$HOME"
unset KONSOLE_DBUS_SERVICE KONSOLE_DBUS_SESSION VSCODE_IPC_HOOK_CLI
setxkbmap -layout us,ru -option grp:ctrl_shift_toggle
mkdir -p "$HOME/data/User" "$HOME/extensions" "$HOME/.local/bin" "$HOME/.local/share/keyflip"
cp "$build/keyflip" "$HOME/.local/bin"
cp integrations/keyflip.zsh "$HOME/.local/share/keyflip/"
cat > "$HOME/.zshrc" <<'ZSH'
source "$HOME/.local/share/keyflip/keyflip.zsh"
functions[_original_keyflip_receive]=$functions[_keyflip_receive]
_keyflip_receive() {
    _original_keyflip_receive "$@"
    print -r -- "$BUFFER" >> "$HOME/state"
}
ZSH
cat > "$HOME/data/User/settings.json" <<'JSON'
{"telemetry.telemetryLevel":"off","update.mode":"none","extensions.autoUpdate":false,"workbench.startupEditor":"none","workbench.tips.enabled":false,"workbench.editor.enablePreview":false,"window.restoreWindows":"none","terminal.integrated.defaultProfile.linux":"zsh"}
JSON
printf 'test Ghbdtn' > "$HOME/keyfliptest.txt"
python3 integrations/package-vscode.py "$HOME/keyflip.vsix"
profile=(--user-data-dir="$HOME/data" --extensions-dir="$HOME/extensions")
env -u LD_LIBRARY_PATH -u QT_PLUGIN_PATH /usr/share/cursor/bin/cursor "${profile[@]}" --install-extension "$HOME/keyflip.vsix"
"$build/keyflip" &
app=$!
"$build/test-field" 2>"$HOME/field.log" &
field=$!
invoke() {
    gdbus call --session --dest org.keyflip.Test --object-path /Field --method "org.keyflip.Test.$@"
}
env -u LD_LIBRARY_PATH -u QT_PLUGIN_PATH /usr/share/cursor/cursor "${profile[@]}" --password-store=basic --disable-gpu --disable-telemetry --disable-workspace-trust --skip-welcome --skip-release-notes --disable-background-networking --host-resolver-rules='MAP * ~NOTFOUND' --new-window "$HOME/keyfliptest.txt" >"$HOME/cursor.log" 2>&1 &
editor=$!
trap 'kill "$app" "$field" "$editor" 2>/dev/null || true; wait "$editor" 2>/dev/null || true' EXIT
for i in {1..100}; do
    wid=$(xdotool search --onlyvisible --name 'keyfliptest.txt' | head -1 || true)
    [[ -n $wid ]] && break
    sleep .15
done
if [[ -z $wid ]]; then tail -5 "$HOME/cursor.log"; exit 1; fi
xprop -id "$wid" WM_CLASS | grep -F '"cursor", "Cursor"'
xdotool windowfocus "$wid"
sleep 4
# Cursor 1.7.54, 800x520 first-run wizard. Skip login and accept the defaults.
xdotool mousemove --window "$wid" 400 380 click 1
for step in theme shortcuts settings; do
    sleep .6
    xdotool mousemove --window "$wid" 400 414 click 1
done
sleep 1
xdotool key ctrl+1 ctrl+End
sleep .3
xdotool key Pause
sleep 1
xdotool key ctrl+s
sleep .4
[[ $(cat "$HOME/keyfliptest.txt") == 'test Привет' ]]
echo 'OK Cursor editor Pause'
"$build/keyflip" --layout us

copy_selection() {
    local got
    invoke SetClipboard false >/dev/null
    xdotool key ctrl+Insert
    for attempt in {1..20}; do
        sleep .05
        got=$(invoke Get)
        [[ $got == *"|$1',)" ]] && return 0
    done
    echo "Expected clipboard <$1>, got $got"
    return 1
}
check_input() {
    xdotool key "$2"
    sleep .7
    xdotool key ctrl+a
    xdotool type 'test Ghbdtn'
    invoke SetClipboard false >/dev/null
    xdotool key Pause
    sleep 1
    xdotool key ctrl+a
    copy_selection 'test Привет'
    xdotool key ctrl+Pause
    sleep 1
    copy_selection 'еуые Ghbdtn'
    xdotool key shift+Pause
    sleep 1
    copy_selection 'еуые ghbdtn'
    echo "OK Cursor $1 Pause / Ctrl+Pause / Shift+Pause"
    "$build/keyflip" --layout us
}
# Never submit the draft. Return to the file and verify its original content.
check_input find ctrl+f
xdotool key Escape
check_input chat ctrl+l
xdotool key ctrl+1 ctrl+a
copy_selection 'test Привет'
xdotool key ctrl+grave
for i in {1..100}; do
    if compgen -G "$XDG_RUNTIME_DIR/keyflip-zle-*" >/dev/null; then break; fi
    sleep .05
done
compgen -G "$XDG_RUNTIME_DIR/keyflip-zle-*" >/dev/null
xdotool type 'echo Ghbdtn'
xdotool key Pause
for i in {1..40}; do
    if [[ -s $HOME/state ]]; then break; fi
    sleep .05
done
[[ $(cat "$HOME/state") == 'echo Привет' ]]
echo 'OK Cursor zsh Pause'
