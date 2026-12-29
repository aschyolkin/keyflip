#!/bin/bash
set -euo pipefail
# Run only on a fresh display, in an isolated D-Bus session.
if [[ ${KEYFLIP_TEST:-} != isolated || ! $DISPLAY =~ ^:[1-9][0-9]+$ ]]; then
    echo "Use tests/run-x11.sh" >&2
    exit 2
fi
setxkbmap -layout us,ru -option grp:ctrl_shift_toggle
mkdir -p "$XDG_CONFIG_HOME"
printf '[General]\nDoubleShift=true\n' > "$XDG_CONFIG_HOME/keyfliprc"
build=${1:-build}
"$build/keyflip" &
app=$!
"$build/test-field" 2> "$HOME/field.log" &
field=$!
trap 'kill "$field" "$app" 2>/dev/null || true' EXIT
invoke() {
    gdbus call --session --dest org.keyflip.Test --object-path /Field --method "org.keyflip.Test.$@"
}
for i in {1..100}; do
    if invoke Get >/dev/null 2>&1; then break; fi
    sleep 0.05
done
sleep 0.6
id=$(xdotool search --pid "$field" --name 'KeyFlip test field' | head -1)
xdotool windowfocus "$id"
sleep 1
gdbus call --session --dest org.keyflip.KeyFlip --object-path /StatusNotifierItem --method org.freedesktop.DBus.Properties.Get org.kde.StatusNotifierItem IconName
failures=0
expect() {
    local hotkey=$1 expected="$2|sentinel" got=""
    if [[ $hotkey == double-shift ]]; then
        "$build/test-field" --double-shift
    else
        xdotool key "$hotkey"
    fi
    for i in {1..30}; do
        sleep 0.04
        got=$(invoke Get)
        if [[ "$got" == "('$expected',)" ]]; then
            echo "OK $hotkey"
            return
        fi
    done
    echo "FAIL $hotkey $got expected $expected"
    failures=$((failures+1))
}
expect Pause 'test Привет  ||1'
expect Pause 'test Ghbdtn  ||0'
invoke Reset 'ghbdtnб' 7 0 false
for i in {1..5}; do
    expect Pause 'привет,||1'
    expect Pause 'ghbdtnб||0'
done
invoke Reset 'Ghbdtn' 6 0 false
expect double-shift 'Привет||1'
expect double-shift 'Ghbdtn||0'
xdotool key Shift_L Left Right Shift_L
sleep 0.3
[[ "$(invoke Get)" == "('Ghbdtn||0|sentinel',)" ]] || failures=$((failures+1))
invoke Reset "Ghbdtn vbh" 0 10 false
expect ctrl+Pause 'Привет мир|Привет мир|1'
expect shift+Pause 'Привет Мир|Привет Мир|1'
expect shift+Pause 'привет мир|привет мир|1'
expect shift+Pause 'ПРИВЕТ МИР|ПРИВЕТ МИР|1'
expect shift+Pause 'Привет мир|Привет мир|1'
invoke Reset "руддщ" 5 0 false
expect Pause 'hello||0'
invoke Reset "test hello" 10 0 false
expect shift+Pause 'test HELLO||0'
invoke Reset "😀 Ghbdtn" 9 0 false
expect Pause "😀 Привет||1"
invoke Reset "руддщ tail" 0 5 false
expect ctrl+Pause "hello tail|hello|0"
invoke Reset "ghbdtn" 6 0 false
xdotool key ctrl+Pause
sleep 0.3
[[ "$(invoke Get)" == "('ghbdtn||0|sentinel',)" ]] || failures=$((failures+1))
invoke Reset "ghbdtn" 6 0 true
xdotool key Pause
sleep 0.3
[[ "$(invoke Get)" == "('ghbdtn||0|sentinel',)" ]] || failures=$((failures+1))
exit "$failures"
