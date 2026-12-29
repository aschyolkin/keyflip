#!/bin/bash
set -euo pipefail
[[ ${KEYFLIP_TEST:-} == isolated && $DISPLAY =~ ^:[1-9][0-9]+$ ]]
build=${1:-build}
setxkbmap -layout us,ru -option grp:ctrl_shift_toggle
mkdir -p "$XDG_CONFIG_HOME"
trap 'kill "${app:-}" "${pid:-}" 2>/dev/null || true' EXIT

start_keyflip() {
    "$build/keyflip" &
    app=$!
    sleep 1
    kill -0 "$app"
}
open_terminal() {
    : > "$HOME/ready"
    : > "$HOME/unexpected"
    konsole --separate -e "$@" &
    pid=$!
    wid=$(timeout 8 xdotool search --sync --pid "$pid" --onlyvisible --name . | head -1)
    xdotool windowfocus "$wid"
    sleep 0.5
    [[ $(cat "$HOME/ready") == 0 ]]
}
close_terminal() {
    kill "$pid"
    wait "$pid" || true
    unset pid
}
no_input() {
    xdotool key "$@"
    sleep 0.6
    [[ ! -s $HOME/unexpected && $(cat "$HOME/ready") == 0 ]]
    kill -0 "$pid" "$app"
}

# Default settings must leave even a recognizable shell prompt alone.
prompt='user@host:~$ echo '
fixture="$PWD/tests/konsole-shell.py"
cp /usr/bin/python3 "$HOME/ssh"
start_keyflip
open_terminal "$HOME/ssh" "$fixture" "$prompt" ghbdtn
no_input Pause shift+Pause
close_terminal
echo 'OK Konsole terminal mode off'
kill "$app"
wait "$app" || true
printf '[General]\nTerminalMode=true\n' > "$XDG_CONFIG_HOME/keyfliprc"
start_keyflip

# Observe Readline without accepting the line or loading a shell integration.
cat > "$HOME/probe" <<'BASH'
capture_buffer() { printf '%s' "$READLINE_LINE" > "$HOME/state"; }
bind -x '"\C-x\C-l":capture_buffer'
ambiguous_word() { READLINE_LINE="echo ghbdtnб"; READLINE_POINT=${#READLINE_LINE}; }
bind -x '"\C-x\C-u":ambiguous_word'
printf 0 > "$HOME/ready"
unset PROMPT_COMMAND
BASH
open_terminal env PS1='test$ ' PROMPT_COMMAND='source "$HOME/probe"' bash --noprofile --norc -i
check_line() {
    : > "$HOME/state"
    xdotool key ctrl+x ctrl+l
    sleep 0.3
    echo "Bash $(cat "$HOME/state")"
    [[ $(cat "$HOME/state") == "echo $1" ]]
}
xdotool type 'echo ghbdtn'
xdotool key ctrl+Pause
sleep 0.5
check_line ghbdtn
# No intervening keys between consecutive Pause presses.
for group in 1 0 1; do
    xdotool key Pause
    sleep 0.7
    [[ $("$build/test-field" --group) == "$group" ]]
done
check_line привет
xdotool key shift+Pause
sleep 0.7
check_line ПРИВЕТ
xdotool key Pause
sleep 0.7
check_line GHBDTN
for action in repeat move readline expire; do
    xdotool key ctrl+x ctrl+u End
    sleep .25
    xdotool key Pause
    sleep .65
    [[ $("$build/test-field" --group) == 1 ]]
    case $action in
        move) xdotool key Left Right; sleep .25 ;;
        readline) xdotool key ctrl+a ctrl+e; sleep .25 ;;
        expire) sleep 10.1 ;;
    esac
    xdotool key Pause
    sleep .65
    if [[ $action == repeat ]]; then check_line 'ghbdtnб'; else check_line 'ghbdtn?'; fi
done
close_terminal
echo 'OK Konsole Bash'

# Only the executable names are real. No client connects to another machine.
for name in ssh docker kubectl tmux; do
    if [[ $name != ssh ]]; then cp /usr/bin/python3 "$HOME/$name"; fi
    open_terminal "$HOME/$name" "$fixture" "$prompt" ghbdtn привет ghbdtn GHBDTN
    no_input ctrl+Pause
    for n in 1 2 3; do
        key=Pause
        if (( n == 3 )); then key=shift+Pause; fi
        xdotool key "$key"
        sleep 0.7
        [[ $(cat "$HOME/ready") == "$n" && ! -s $HOME/unexpected ]]
        [[ $("$build/test-field" --group) == $((n == 1)) ]]
    done
    close_terminal
    echo "OK Konsole $name"
done

for line in 'Password: ' '[sudo] password for user: ' 'user@host:~$ ******' \
            'user@host:~$ Пароль: ' 'user@host:~$ password: test' \
            'user@host:~$ ••••••' 'user@host:~$ ' '' 'ghbdtn'; do
    open_terminal "$HOME/ssh" "$fixture" "$line" ''
    no_input Pause shift+Pause
    close_terminal
done
echo 'OK Konsole hidden input and missing prompt'
