#!/bin/bash
set -euo pipefail
[[ $KEYFLIP_TEST == isolated && $DISPLAY =~ ^:[1-9][0-9]+$ ]]
setxkbmap -layout us,ru -option grp:ctrl_shift_toggle
build=${1:-build}
"$build/test-field" 2>"$HOME/field.log" &
field=$!
invoke() {
    gdbus call --session --dest org.keyflip.Test --object-path /Field --method "org.keyflip.Test.$@"
}
"$build/keyflip" 2>"$HOME/keyflip.log" &
app=$!
trap 'kill "$field" "$app" "${editor:-}" 2>/dev/null || true; wait "${editor:-}" 2>/dev/null || true' EXIT
cat >"$HOME/index.html" <<'HTML'
<!DOCTYPE html><meta charset="utf-8"><title>KeyFlip Chrome</title>
<style>input,textarea,div {display:block; width:600px; font-size:24px; height:55px; border:solid 1px}</style>
<input autofocus value="test Ghbdtn"><textarea>test Ghbdtn</textarea><div contenteditable>test Ghbdtn</div><input type=password value="test Ghbdtn">
<script>
setInterval(()=>{
let e=document.activeElement;
let s=e.isContentEditable?window.getSelection().toString():e.value?.slice(e.selectionStart,e.selectionEnd);
document.title="KeyFlip Chrome|"+e.tagName+"|"+(e.value||e.textContent)+"|"+s+"|";
},50)
</script>
HTML
env -u LD_LIBRARY_PATH -u QT_PLUGIN_PATH /usr/bin/google-chrome --user-data-dir="$HOME/localchrome" --no-first-run --no-default-browser-check --disable-background-networking --disable-sync --password-store=basic --disable-gpu --disable-extensions --ozone-platform=x11  "file://$HOME/index.html" >"$HOME/log" 2>&1 &
editor=$!
for i in {1..100}; do
    wid=$(xdotool search --onlyvisible --name 'KeyFlip Chrome' |head -1 || true)
    [[ -n $wid ]] && break
    sleep .12
done
if [[ -z $wid ]]; then tail -5 "$HOME/log"; exit 1; fi
xdotool windowfocus "$wid"
invoke SetClipboard false
sleep .2
xdotool key ctrl+End
check() {
    local result
    for attempt in {1..32}; do
        sleep .06
        result=$(xdotool getwindowname "$wid")
        if [[ $result == "KeyFlip Chrome|$1 - "* ]]; then
            sleep .16
            echo "OK $1"
            return 0
        fi
    done
    echo "Expected $1, got $result"
    tail -5 "$HOME/keyflip.log"
    return 1
}
for tag in INPUT TEXTAREA DIV; do
    check "$tag|test Ghbdtn||"
    if [[ $tag == INPUT ]]; then
        invoke SetBinaryClipboard
        xdotool key Pause
        check 'INPUT|test Привет||'
        xdotool key Pause
        check 'INPUT|test Ghbdtn||'
        xdotool key ctrl+a Pause
        sleep .65
        check 'INPUT|test Ghbdtn|test Ghbdtn|'
        xdotool key ctrl+Pause
        check 'INPUT|еуые Привет|еуые Привет|'
        xdotool key ctrl+Pause
        check 'INPUT|test Ghbdtn|test Ghbdtn|'
        [[ "$(invoke BinaryClipboardIntact)" == '(true,)' ]]
        xdotool key End
        invoke SetClipboard false
    fi
    if [[ $tag == TEXTAREA ]]; then
        [[ "$(invoke GetClipboard)" == "('sentinel|',)" ]]
        echo "OK KDE clipboard"
        invoke SetClipboard true
    fi
    xdotool key Pause
    check "$tag|test Привет||"
    xdotool key Pause
    check "$tag|test Ghbdtn||"
    xdotool key ctrl+a ctrl+Pause
    check "$tag|еуые Привет|еуые Привет|"
    xdotool key shift+Pause
    check "$tag|еуые привет|еуые привет|"
    "$build/keyflip" --layout us
    xdotool key Tab ctrl+End
done
[[ "$(invoke GetClipboard)" == "('sentinel|<b>sentinel</b>',)" ]]
echo "OK HTML clipboard"
xdotool key Pause
sleep .95
check 'INPUT|test Ghbdtn||'
echo "OK password unchanged"

invoke SetBinaryClipboard
xdotool key Pause
sleep .8
check 'INPUT|test Ghbdtn||'
[[ "$(invoke BinaryClipboardIntact)" == '(true,)' ]]
"$build/keyflip" --layout us
xdotool key ctrl+l
xdotool type --delay 45 'test Ghbdtn'
sleep .3
xdotool key Pause
sleep .95
[[ "$(invoke BinaryClipboardIntact)" == '(true,)' ]]
xdotool key ctrl+a ctrl+c
sleep .25
[[ "$(invoke GetClipboard)" == "('test Привет|',)" ]]
echo "OK Chrome address bar with binary clipboard"
