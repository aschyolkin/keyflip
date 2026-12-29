#!/bin/bash
set -euo pipefail
[[ $KEYFLIP_TEST == isolated && $DISPLAY =~ ^:[1-9][0-9]+$ ]]
setxkbmap -layout us,ru -option grp:ctrl_shift_toggle
build=${1:-build}
mkdir -p "$XDG_CONFIG_HOME"
printf '[General]\nExtraX11=true\n' > "$XDG_CONFIG_HOME/keyfliprc"
"$build/keyflip" &
app=$!
trap 'kill "$app" "${editor:-}" 2>/dev/null || true' EXIT
/usr/bin/python3 - <<'PY' &
import tkinter as tk
root = tk.Tk(className="UnlistedEditor")
field = tk.Entry(root)
field.pack()
field.insert(0, "test Ghbdtn")
field.icursor(tk.END)
# Simulate an editor which selects the prefix but refuses Copy.
def block_first_char(event):
    if field.selection_present() and field.index(tk.SEL_LAST) == 1:
        return "break"
field.bind("<Control-Insert>", block_first_char)
second = tk.Entry(root)
second.pack()
second.insert(0, "ghbdtnб")
third = tk.Entry(root)
third.pack()
third.insert(0, "привет,")
field.focus_force()
def report():
    active = root.focus_get()
    entry = active if active in (second, third) else field
    # Tk may own PRIMARY for an empty range after Shift+Home.
    length = entry.index(tk.SEL_LAST) - entry.index(tk.SEL_FIRST) if entry.selection_present() else 0
    root.title(f"Unlisted|{entry.get()}|{entry.index(tk.INSERT)}|{length}")
    root.after(40, report)
report()
root.mainloop()
PY
editor=$!
wid=$(timeout 8 xdotool search --sync --onlyvisible --name 'Unlisted' |head -1)
xdotool windowfocus "$wid"
sleep 1
# No prefix at column zero. Pause must not move the caret into the text.
xdotool key Home
sleep .2
[[ $(xdotool getwindowname "$wid") == 'Unlisted|test Ghbdtn|0|0' ]]
xdotool key Pause
sleep 1
[[ $(xdotool getwindowname "$wid") == 'Unlisted|test Ghbdtn|0|0' ]]
xdotool key Right Pause
sleep 1
[[ $(xdotool getwindowname "$wid") == 'Unlisted|test Ghbdtn|1|0' ]]
xdotool key End
for expected in 'test Привет' 'test Ghbdtn'; do
    xdotool key Pause
    sleep 1
    result=$(xdotool getwindowname "$wid")
    echo "$result"
    [[ $result == "Unlisted|$expected|"* ]]
done
xdotool key Home shift+End ctrl+Pause
sleep 1
result=$(xdotool getwindowname "$wid")
echo "$result"
[[ $result == "Unlisted|еуые Привет|"* ]]
xdotool key shift+Pause
sleep 1
result=$(xdotool getwindowname "$wid")
echo "$result"
[[ $result == "Unlisted|еуые привет|"* ]]
# Both fields have the same prefix and X window. The second field must not
# restore the first field's ambiguous original after a focus change.
xdotool key Tab End
sleep .25
for expected in 'привет,' 'ghbdtnб' 'привет,' 'ghbdtn?'; do
    if [[ $expected == 'ghbdtn?' ]]; then
        xdotool key Tab End
        sleep .25
    fi
    xdotool key Pause
    sleep .8
    result=$(xdotool getwindowname "$wid")
    echo "$result"
    [[ $result == "Unlisted|$expected|"* ]]
done
