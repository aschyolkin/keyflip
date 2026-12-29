#!/usr/bin/env bash
# Run only in a disposable build container with /src mounted read-only.
set -euo pipefail
source /etc/os-release
qt=6
case "$ID" in
    ubuntu|debian)
        if [[ $ID == ubuntu ]]; then
            qt=5
            qt_packages=(qtbase5-dev libkf5config-dev libkf5globalaccel-dev)
        else
            qt_packages=(qt6-base-dev qt6-declarative-dev libkf6config-dev libkf6globalaccel-dev)
        fi
        export DEBIAN_FRONTEND=noninteractive
        apt-get update
        apt-get install -y --no-install-recommends build-essential cmake ninja-build \
            pkg-config dpkg-dev file "${qt_packages[@]}" libatspi2.0-dev libglib2.0-dev \
            libxkbcommon-dev xkb-data libx11-dev libxres-dev libxtst-dev libxi-dev libxcb1-dev \
            libfcitx5core-dev libfcitx5utils-dev dbus-daemon python3-dbus python3-gi gir1.2-glib-2.0 hunspell-ru
        ;;
    fedora)
        dnf install -y --setopt=install_weak_deps=False gcc-c++ cmake ninja-build \
            pkgconf-pkg-config rpm-build qt6-qtbase-devel qt6-qtdeclarative-devel \
            kf6-kconfig-devel kf6-kglobalaccel-devel at-spi2-core-devel glib2-devel \
            libxkbcommon-devel xkeyboard-config libX11-devel libXres-devel libXtst-devel \
            libXi-devel libxcb-devel fcitx5-devel dbus-daemon python3-dbus python3-gobject-base
        ;;
    arch)
        pacman -Syu --needed --noconfirm base-devel cmake ninja qt6-base qt6-declarative \
            kconfig kglobalaccel at-spi2-core glib2 libxkbcommon xkeyboard-config \
            libx11 libxres libxtst libxi libxcb fcitx5 dbus python-dbus python-gobject
        ;;
    *) echo "Unsupported image: $ID" >&2; exit 1 ;;
esac

build=/tmp/keyflip-build
cmake -S /src -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
    -DKEYFLIP_QT_MAJOR="$qt" -DKEYFLIP_FCITX5=ON -DBUILD_TESTING=ON
version=$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$build/CMakeCache.txt")
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]
if [[ -n ${RELEASE_TAG:-} && $RELEASE_TAG != "v$version" ]]; then
    echo "Tag $RELEASE_TAG does not match CMake version $version" >&2
    exit 1
fi
cmake --build "$build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
# The D-Bus test is optional for local builds but required for packages.
ctest --test-dir "$build" -N | grep -Fw wayland-layout
ctest --test-dir "$build" --output-on-failure --no-tests=error

cd "$build"
case "$ID" in
    ubuntu|debian)
        cpack -G DEB -D "CPACK_DEBIAN_FILE_NAME=keyflip_${version}_${ID}${VERSION_ID}_amd64.deb"
        cp ./*.deb /out/
        ;;
    fedora)
        cpack -G RPM -D CPACK_RPM_FILE_NAME=RPM-DEFAULT -D CPACK_RPM_PACKAGE_RELEASE_DIST=ON \
            -D CPACK_RPM_PACKAGE_LICENSE=unknown \
            -D CPACK_RPM_PACKAGE_RECOMMENDS=hunspell-ru \
            -D 'CPACK_RPM_PACKAGE_REQUIRES=at-spi2-core, xkeyboard-config'
        cp ./*.rpm /out/
        ;;
    arch)
        # makepkg runs as a regular user and packages the same build CTest just tested.
        useradd --create-home builder
        chown builder "$build"
        cd /home/builder
        sed "s/@VERSION@/$version/" /src/packaging/PKGBUILD.in > PKGBUILD
        runuser -u builder -- makepkg --noconfirm
        cp ./*.pkg.tar.zst /out/
        ;;
esac
