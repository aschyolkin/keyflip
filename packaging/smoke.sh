#!/usr/bin/env bash
# Start from a fresh image without build dependencies.
set -euo pipefail
source /etc/os-release
case "$ID" in
    ubuntu|debian)
        export DEBIAN_FRONTEND=noninteractive
        apt-get update
        apt-get install -y --no-install-recommends /out/*.deb
        ;;
    fedora)
        dnf install -y --setopt=install_weak_deps=False /out/*.rpm
        ;;
    arch)
        pacman -Syu --noconfirm
        pacman -U --noconfirm /out/*.pkg.tar.zst
        ;;
    *) echo "Unsupported image: $ID" >&2; exit 1 ;;
esac

test -f /usr/share/applications/org.keyflip.KeyFlip.desktop
test -f /usr/share/keyflip/keyflip.zsh
test -f /usr/share/fcitx5/addon/keyflip.conf
shopt -s nullglob
modules=(/usr/lib*/fcitx5/keyflip.so /usr/lib/*/fcitx5/keyflip.so)
test -f "${modules[0]:-}"
actual=$(printf 'Ghbdtn' | /usr/bin/keyflip --filter word)
if [[ $actual != Привет ]]; then
    printf 'Unexpected --filter word result: %s\n' "$actual" >&2
    exit 1
fi
