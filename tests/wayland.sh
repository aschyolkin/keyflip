#!/bin/bash
set -euo pipefail

sandbox=$(mktemp -d)
trap 'rm -rf -- "$sandbox"' EXIT
mkdir -m 700 "$sandbox/run" "$sandbox/config"
cat > "$sandbox/config/kxkbrc" <<'CONFIG'
[Layout]
Use=true
LayoutList=de,ru,us
SwitchMode=Global
CONFIG

# KWin may have CAP_SYS_NICE on disk. A virtual session needs no privileges
# and a container drops that capability. Use a private, unprivileged copy.
if [[ ${2:-} == --kwin ]]; then
    install -m 755 "$(command -v kwin_wayland)" "$sandbox/kwin_wayland"
fi
# Start the bus itself with a clean environment, including for activated services.
env -i PATH="$sandbox:/usr/bin:/bin" LANG=C.UTF-8 HOME="$sandbox" KEYFLIP_TEST=isolated \
    XDG_CONFIG_HOME="$sandbox/config" XDG_RUNTIME_DIR="$sandbox/run" XDG_SESSION_TYPE=wayland \
    DBUS_SYSTEM_BUS_ADDRESS="unix:path=$sandbox/no-system-bus" LIBGL_ALWAYS_SOFTWARE=1 \
    dbus-run-session -- /usr/bin/python3 "$(dirname "$0")/wayland.py" "$@"
