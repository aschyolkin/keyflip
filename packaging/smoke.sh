#!/usr/bin/env bash
# Start from a fresh image without build dependencies.
set -euo pipefail
source /etc/os-release
license=/usr/share/doc/keyflip/copyright
case "$ID" in
    ubuntu|debian)
        # shellcheck source=packaging/apt.sh
        source "$(dirname "$0")/apt.sh"
        install_apt_packages /out/*.deb
        ;;
    fedora)
        dnf install -y --setopt=install_weak_deps=False /out/*.rpm
        ;;
    arch)
        pacman -Syu --noconfirm
        pacman -U --noconfirm /out/*.pkg.tar.zst
        license=/usr/share/licenses/keyflip/LICENSE
        ;;
    *) echo "Unsupported image: $ID" >&2; exit 1 ;;
esac

test -f /usr/share/applications/org.keyflip.KeyFlip.desktop
grep -Fxq 'Icon=keyflip' /usr/share/applications/org.keyflip.KeyFlip.desktop
for icon in keyflip keyflip-dark keyflip-paused keyflip-paused-dark; do
    test -s "/usr/share/icons/hicolor/scalable/apps/$icon.svg"
done
grep -q 'GNU AFFERO GENERAL PUBLIC LICENSE' "$license"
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
