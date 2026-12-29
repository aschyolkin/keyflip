#!/bin/bash
set -euo pipefail
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
mkdir -m 700 "$tmp/run"
# The inner shell expands its own HOME, pid and arguments on the private bus.
# shellcheck disable=SC2016
env -i HOME="$tmp" LANG=C.UTF-8 PATH=/usr/bin:/bin KEYFLIP_TEST=isolated \
    XDG_RUNTIME_DIR="$tmp/run" XDG_DATA_DIRS="${1:-}/usr/share:/usr/share" \
    FCITX_ADDON_DIRS="${1:-}/usr/lib/$(dpkg-architecture -qDEB_HOST_MULTIARCH)/fcitx5:/usr/lib/$(dpkg-architecture -qDEB_HOST_MULTIARCH)/fcitx5" \
    dbus-run-session -- bash -ec '
        fcitx5 --disable=wayland,xcb,classicui,notificationitem >"$HOME/fcitx.log" 2>&1 &
        pid=$!
        # Fcitx writes its settings on shutdown. Wait before removing HOME.
        stop_fcitx() {
            kill "$pid" 2>/dev/null || true
            wait "$pid" || true
        }
        trap stop_fcitx EXIT
        python3 "$1" || { tail -20 "$HOME/fcitx.log"; exit 1; }
    ' bash "$(dirname "$0")/fcitx.py"
