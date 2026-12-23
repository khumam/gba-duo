#!/bin/sh
# Run in a disposable Debian build container. A separate apt database keeps
# build-host packages out of the target dependency graph.
set -eu
root=${1:?absolute target sysroot}
mkdir -p "$root" /tmp/debs /tmp/index/partial
echo 'deb [arch=arm64] https://deb.debian.org/debian bullseye main' >/tmp/brick.list
touch /tmp/empty
apt_target() {
    apt-get -o Dir::Etc::sourcelist=/tmp/brick.list -o Dir::Etc::sourceparts=- \
        -o Dir::State::status=/tmp/empty -o Dir::State::lists=/tmp/index \
        -o APT::Architecture=arm64 -o Dir::Cache::archives=/tmp/debs "$@"
}
apt_target update
apt_target install --download-only --no-install-recommends -y libc6-dev libstdc++-10-dev \
    libssl-dev libarchive-dev libcurl4-openssl-dev libjson-c-dev libjpeg62-turbo-dev \
    libpng-dev libfreetype-dev zlib1g-dev libasound2-dev libudev-dev
sh "$(dirname "$0")/extract.sh" "$root" /tmp/debs
