#!/bin/bash
set -euo pipefail
[[ $KEYFLIP_TEST == isolated && $DISPLAY =~ ^:[1-9][0-9]+$ ]]
build=${1:-build}
export ZDOTDIR="$HOME"
unset KONSOLE_DBUS_SERVICE KONSOLE_DBUS_SESSION
python3 integrations/package-vscode.py "$build/keyflip.vsix"
setxkbmap -layout us,ru -option grp:ctrl_shift_toggle
mkdir -p "$XDG_CONFIG_HOME"
printf '[General]\nTranslit=Shift+F8\n' > "$XDG_CONFIG_HOME/keyfliprc"
"$build/keyflip" 2>"$HOME/keyflip.log" &
app=$!
cleanup() { kill "$app" "${editor:-}" 2>/dev/null || true; wait "${editor:-}" 2>/dev/null || true; }
trap cleanup EXIT
mkdir -p "$HOME/data/User" "$HOME/extensions"
mkdir -p "$HOME/.local/bin" "$HOME/.local/share/keyflip"
cp "$build/keyflip" "$HOME/.local/bin"
cp integrations/keyflip.zsh "$HOME/.local/share/keyflip/"
env -u LD_LIBRARY_PATH -u QT_PLUGIN_PATH -u VSCODE_IPC_HOOK_CLI code --user-data-dir="$HOME/data" --extensions-dir="$HOME/extensions" --install-extension "$build/keyflip.vsix"
cat > "$HOME/.zshrc" <<'ZSH'
source "$HOME/.local/share/keyflip/keyflip.zsh"
functions[_original_keyflip_receive]=$functions[_keyflip_receive]
_keyflip_receive() {
    _original_keyflip_receive "$@"
    print -r -- "$BUFFER" >> "$HOME/state"
}
ZSH
cat > "$HOME/data/User/settings.json" <<'JSON'
{"telemetry.telemetryLevel":"off","update.mode":"none","extensions.autoUpdate":false,"workbench.startupEditor":"none","workbench.tips.enabled":false,"workbench.editor.enablePreview":false,"chat.disableAIFeatures":true,"security.workspace.trust.enabled":false,"window.restoreWindows":"none","terminal.integrated.defaultProfile.linux":"zsh"}
JSON
printf 'test Ghbdtn' > "$HOME/keyfliptest.txt"
env -u LD_LIBRARY_PATH -u QT_PLUGIN_PATH -u VSCODE_IPC_HOOK_CLI /usr/share/code/code --user-data-dir="$HOME/data" --extensions-dir="$HOME/extensions" --password-store=basic --disable-gpu --disable-telemetry --disable-workspace-trust --skip-welcome --skip-release-notes --new-window "$HOME/keyfliptest.txt" >"$HOME/code.log" 2>&1 &
editor=$!
for _ in {1..120}; do
  wid=$(xdotool search --onlyvisible --name 'keyfliptest.txt' |head -1 || true)
  [[ -n $wid ]] && break
  sleep .15
done
if [[ -z $wid ]]; then tail -10 "$HOME/code.log"; exit 1; fi
xdotool windowfocus "$wid"
sleep 2
xdotool mousemove --window "$wid" 375 100 click 1
xdotool key ctrl+End
sleep .3
check_file() {
    sleep .4
    xdotool key ctrl+s
    sleep .3
    local got
    got=$(cat "$HOME/keyfliptest.txt")
    echo "$1 <$got>"
    [[ "$got" == "$2" ]]
}
xdotool key Pause
sleep .6
check_file first 'test Привет'
xdotool key Pause
check_file second 'test Ghbdtn'
xdotool key --repeat 9 --repeat-delay 65 Pause
sleep .5
check_file burst 'test Привет'
xdotool key ctrl+z
check_file undo 'test Ghbdtn'
xdotool key ctrl+Pause
check_file no-selection 'test Ghbdtn'
xdotool key ctrl+a ctrl+Pause
check_file selection 'еуые Привет'
xdotool key ctrl+End ctrl+Pause
check_file selection-undo 'test Ghbdtn'
xdotool key ctrl+a ctrl+Pause
check_file selection-again 'еуые Привет'
xdotool key shift+Pause
check_file case 'еуые привет'
"$build/keyflip" --layout us
xdotool key ctrl+a
xdotool type 'shch j'
xdotool key ctrl+a shift+F8
check_file translit 'щ й'
# Reverse transliteration would give "shch y". Restore the exact input.
xdotool key ctrl+End shift+F8
check_file translit-undo 'shch j'
xdotool key ctrl+Home shift+F8
check_file wrong-position 'shch j'
printf '[General]\nTranslit=Shift+F8\nUndoSelection=false\nReselect=false\n' > "$XDG_CONFIG_HOME/keyfliprc"
xdotool key ctrl+a shift+F8
check_file translit-collapsed 'щ й'
xdotool key shift+F8
check_file undo-disabled 'щ й'
printf '[General]\nExcluded=Code.desktop\n' > "$XDG_CONFIG_HOME/keyfliprc"
xdotool key ctrl+End alt+Pause
check_file direct-excluded 'щ й'
printf '[General]\nTranslit=Shift+F8\n' > "$XDG_CONFIG_HOME/keyfliprc"
"$build/keyflip" --layout us
xdotool key ctrl+grave
for _ in {1..100}; do
    if compgen -G "$XDG_RUNTIME_DIR/keyflip-zle-*" >/dev/null; then break; fi
    sleep .05
done
compgen -G "$XDG_RUNTIME_DIR/keyflip-zle-*" >/dev/null
xdotool type 'echo Ghbdtn'
xdotool key --repeat 10 --repeat-delay 65 Pause
sleep .9
for _ in {1..5}; do
    printf '%s\n' 'echo Привет' 'echo Ghbdtn'
done | diff -u - "$HOME/state"
echo 'OK VS Code zsh Pause x10'
