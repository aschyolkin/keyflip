#!/bin/bash
set -euo pipefail
sandbox=$(mktemp -d)
trap 'rm -rf -- "$sandbox"' EXIT
export HOME=$sandbox XDG_CONFIG_HOME=$sandbox/config XDG_DATA_HOME=$sandbox/data
export XDG_RUNTIME_DIR=$sandbox/run XDG_CACHE_HOME=$sandbox/cache
mkdir -m 700 "$XDG_RUNTIME_DIR"
unset SESSION_MANAGER AT_SPI_BUS_ADDRESS WAYLAND_DISPLAY DBUS_SESSION_BUS_ADDRESS
export QT_LINUX_ACCESSIBILITY_ALWAYS_ON=1 QT_QPA_PLATFORM=xcb XDG_SESSION_TYPE=x11
export KEYFLIP_TEST=isolated
suite=tests/x11.sh
if [[ $# -ge 2 ]]; then suite=tests/kde.sh; fi
case "${2:-}" in
    kickoff|kickoff-no-atspi) suite=tests/kickoff.sh ;;
    vscode|cursor|freelens|writer|chrome|other|clipboard|konsole-shell) suite="tests/$2.sh" ;;
esac
xvfb-run -a -s '-screen 0 1024x768x24 -noreset' dbus-run-session -- bash "$suite" "$@"
