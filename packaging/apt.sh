#!/usr/bin/env bash
# Sourced only inside the disposable Ubuntu/Debian package containers.
install_apt_packages() {
    export DEBIAN_FRONTEND=noninteractive
    local sources=/etc/apt/sources.list.d/ubuntu.sources
    local opts=(-o Acquire::http::Timeout=15 -o Acquire::Retries=2 -o APT::Update::Error-Mode=any)
    if [[ $ID == ubuntu && ${GITHUB_ACTIONS:-} == true && -f $sources ]]; then
        # The hosted runner and the public Ubuntu archive can be far apart.
        # Try the Azure mirror first, retaining the image's signed sources.
        cp "$sources" /tmp/keyflip-ubuntu.sources
        sed -i 's|http://archive.ubuntu.com/ubuntu|http://azure.archive.ubuntu.com/ubuntu|g' "$sources"
        if apt-get "${opts[@]}" update &&
            apt-get "${opts[@]}" install -y --no-install-recommends --download-only "$@"; then
            apt-get "${opts[@]}" install -y --no-install-recommends "$@"
            return
        fi
        cp /tmp/keyflip-ubuntu.sources "$sources"
    fi
    apt-get "${opts[@]}" update
    apt-get "${opts[@]}" install -y --no-install-recommends "$@"
}
