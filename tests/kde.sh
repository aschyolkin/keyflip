#!/bin/bash
set -euo pipefail
if [[ ${KEYFLIP_TEST:-} != isolated || ! $DISPLAY =~ ^:[1-9][0-9]+$ ]]; then
    echo "Use tests/run-x11.sh" >&2
    exit 2
fi
build=${1:-build}
export ZDOTDIR="$HOME"
setxkbmap -layout us,ru -option grp:ctrl_shift_toggle
if [[ $2 == tray ]]; then
    case ${3:-dark} in
        dark) suffix=-dark; other=light; other_suffix= ;;
        light) suffix=; other=dark; other_suffix=-dark ;;
        *) exit 2 ;;
    esac
    themes=$XDG_DATA_HOME/plasma/desktoptheme
    mkdir -p "$XDG_CONFIG_HOME" "$themes"/{dark,light}
    printf '[Colors:Window]\nBackgroundNormal=42,46,50\n' > "$themes/dark/colors"
    printf '[Colors:Window]\nBackgroundNormal=239,240,241\n' > "$themes/light/colors"
    set_theme() {
        printf '[Theme]\nname=%s\n' "$1" > "$XDG_CONFIG_HOME/plasmarc.new"
        mv "$XDG_CONFIG_HOME"/plasmarc{.new,}
    }
    set_theme "${3:-dark}"
fi
start_keyflip() {
    "$build/keyflip" &
    app=$!
}
if [[ $2 != konsole-late && $2 != konsole-clients ]]; then start_keyflip; fi
trap 'kill "${app:-}" "${pid:-}" 2>/dev/null || true' EXIT
case $2 in
    tray)
        notifier=(org.keyflip.KeyFlip /StatusNotifierItem org.kde.StatusNotifierItem)
        check_icon() {
            /usr/bin/python3 tests/tray.py "$1"
        }
        toggle_pause() {
            busctl --user call "${notifier[@]}" Activate ii 100 100
            sleep 0.2
            xdotool key Down Return
        }
        check_icon "keyflip$suffix"
        toggle_pause
        check_icon "keyflip-paused$suffix"
        set_theme "$other"
        check_icon "keyflip-paused$other_suffix"
        toggle_pause
        check_icon "keyflip$other_suffix"
        set_theme "${3:-dark}"
        check_icon "keyflip$suffix"
        ;;
    kate)
        : > "$HOME/empty.txt"
        kate -n "$HOME/empty.txt" >"$HOME/kate.log" 2>&1 &
        pid=$!
        sleep 2
        xdotool windowfocus "$(xdotool search --onlyvisible --name 'empty.txt' | head -1)"
        check_line() {
            xdotool key "$1"
            sleep 0.8
            xdotool key ctrl+s
            sleep 0.3
            [[ "$(cat "$HOME/empty.txt")" == "$2" ]]
            echo "OK Kate $1"
        }
        xdotool type 'test Ghbdtn'
        check_line Pause 'test Привет'
        check_line ctrl+Pause 'test Привет'
        xdotool key ctrl+Home shift+End
        check_line ctrl+Pause 'еуые Ghbdtn'
        xdotool key ctrl+Home shift+End
        check_line shift+Pause 'еуые ghbdtn'
        ;;
    konsole-clients)
        # Local stand-ins expose the same process names and raw tty, without
        # any real account, network access or dependence on client versions.
        for name in codex openclaude opencode claude other node; do
            case $name in
                codex|other) marker='› ' ;;
                opencode) marker='     ┃  ' ;;
                claude|openclaude|node) marker=$'❯\u00a0' ;;
            esac
            client="$HOME/$name"
            script="$PWD/tests/konsole-client.py"
            if [[ $name == openclaude ]]; then
                client="$HOME/node"
                script="$HOME/node_modules/@twigpine/openclaude/bin/openclaude"
                install -Dm644 tests/konsole-client.py "$script"
            fi
            cp /usr/bin/python3 "$client"
            : > "$HOME/received"
            : > "$HOME/ready"
            konsole --separate -e "$client" "$script" "$marker" &
            pid=$!
            sleep 1
            xdotool windowfocus "$(xdotool search --pid "$pid" --onlyvisible --name . | head -1)"
            sleep 0.3
            if [[ $name == codex ]]; then
                # The first press must work even without an earlier focus event.
                start_keyflip
                sleep 1
            fi
            [[ $(cat "$HOME/ready") == 0 ]]
            xdotool key ctrl+Pause
            sleep 0.3
            [[ ! -s $HOME/received ]]
            if [[ $name == other || $name == node ]]; then
                xdotool key Pause
                sleep 0.5
                [[ ! -s $HOME/received ]]
            else
                for n in 1 2 3; do
                    key=Pause
                    if (( n == 3 )); then key=shift+Pause; fi
                    xdotool key "$key"
                    sleep 0.7
                    [[ $(cat "$HOME/ready") == "$n" ]]
                    [[ $("$build/test-field" --group) == $((n == 1)) ]]
                done
            fi
            if [[ $name == codex || $name == openclaude ]]; then
                /usr/bin/python3 tests/konsole-selection.py "$name"
                [[ $("$build/test-field" --group) == 1 ]]
                "$build/keyflip" --layout us
            fi
            echo "OK Konsole $name"
            kill "$pid"
            wait "$pid" || true
        done
        ;;
    konsole|konsole-late)
        bursts=${KEYFLIP_TEST_BURSTS:-1}
        if [[ ! $bursts =~ ^[1-9][0-9]*$ ]]; then
            echo 'KEYFLIP_TEST_BURSTS must be a positive integer' >&2
            exit 2
        fi
        if [[ $2 == konsole-late ]]; then
            unset QT_LINUX_ACCESSIBILITY_ALWAYS_ON QT_ACCESSIBILITY
        fi
        install -Dm755 "$build/keyflip" "$HOME/.local/bin/keyflip"
        if [[ $2 == konsole-late ]]; then
            # Keep the layout helper alive across the next press. ZLE must
            # remain the foreground process group throughout the burst.
            mv "$HOME/.local/bin/keyflip" "$HOME/.local/bin/keyflip-real"
            cat > "$HOME/.local/bin/keyflip" <<'HELPER'
#!/bin/sh
if [ "$1" = --layout ]; then sleep 0.045; fi
exec "$HOME/.local/bin/keyflip-real" "$@"
HELPER
            chmod +x "$HOME/.local/bin/keyflip"
        fi
        install -Dm644 integrations/keyflip.zsh "$HOME/.local/share/keyflip/keyflip.zsh"
        cat > "$HOME/.zshrc" <<'ZSH'
source "$HOME/.local/share/keyflip/keyflip.zsh"
functions[_receive_test]=$functions[_keyflip_receive]
_keyflip_receive() {
    _receive_test "$@"
    print -r -- "$CURSOR|$BUFFER" >> "$HOME/steps"
}
capture_buffer() { print -r -- "$BUFFER" >"$HOME/state" }
select_argument() { MARK=5; REGION_ACTIVE=1 }
zle -N capture_buffer
zle -N select_argument
bindkey '^X^L' capture_buffer
bindkey '^X^T' select_argument
ZSH
        konsole --separate -e zsh &
        pid=$!
        sleep 2
        xdotool windowfocus "$(xdotool search --pid "$pid" --onlyvisible --name . | head -1)"
        if [[ $2 == konsole-late ]]; then
            start_keyflip
            sleep 1
        fi
        xdotool type 'echo Ghbdtn'
        # Observe ZLE without sending any other keys between presses.
        for n in {1..10}; do
            xdotool key Pause
            for attempt in {1..100}; do
                if [[ -f $HOME/steps && $(wc -l < "$HOME/steps") -ge $n ]]; then break; fi
                sleep 0.01
            done
            expected='11|echo Ghbdtn'
            if (( n % 2 )); then expected='11|echo Привет'; fi
            got=$(sed -n "${n}p" "$HOME/steps")
            group=$("$build/test-field" --group)
            echo "$2 Pause $n $got group=$group"
            [[ "$got" == "$expected" && $group == $((n % 2)) ]]
        done
        # Also send a burst without waiting for each operation to complete.
        for ((burst=1; burst<=bursts; burst++)); do
            : > "$HOME/steps"
            xdotool key --repeat 10 --delay 15 Pause
            for attempt in {1..200}; do
                if [[ $(wc -l < "$HOME/steps") -ge 10 ]]; then break; fi
                sleep 0.01
            done
            for n in {1..5}; do
                printf '%s\n' '11|echo Привет' '11|echo Ghbdtn'
            done | diff -u - "$HOME/steps"
            [[ $("$build/test-field" --group) == 0 ]]
            echo "OK $2 rapid Pause x10, burst $burst"
        done
        xdotool key Pause
        sleep 0.5
        xdotool key ctrl+x ctrl+l
        sleep 0.3
        [[ "$(cat "$HOME/state")" == 'echo Привет' ]]
        xdotool key shift+Pause
        sleep 0.4
        xdotool key ctrl+x ctrl+l
        sleep 0.3
        [[ "$(cat "$HOME/state")" == 'echo привет' ]]
        xdotool key ctrl+x ctrl+t
        xdotool key ctrl+Pause
        sleep 0.4
        xdotool key ctrl+x ctrl+l
        sleep 0.3
        [[ "$(cat "$HOME/state")" == 'echo ghbdtn' ]]
        echo "OK $2 zsh"
        ;;
    *) exit 2 ;;
esac
