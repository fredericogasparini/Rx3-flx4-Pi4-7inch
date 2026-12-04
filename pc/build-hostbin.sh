#!/bin/sh
# build-hostbin.sh -- rebuild their presenter and touch bridge for this PC (x86-64) into ../hostbin.
# PC only. The host has no libdrm/freetype headers, so this compiles in a throwaway debian:bookworm
# container (apt downloads gcc, libdrm-dev, libfreetype-dev, pkg-config each time). The binaries run on
# the host; RX3_ROOT_PATH is baked in as ../rootfs, like install.sh does on the Pi.
set -eu
BASE=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$BASE/hostbin"
docker run --rm -u 0 -v "$BASE/handoff:/src:ro" -v "$BASE/hostbin:/out" -e R="$BASE/rootfs" \
    -e OWNER="$(id -u):$(id -g)" debian:bookworm sh -ec '
apt-get update -qq >/dev/null
apt-get install -y -qq --no-install-recommends gcc libc6-dev libdrm-dev libfreetype-dev pkg-config >/dev/null 2>&1
cd /src
gcc -O3 -Werror=implicit-function-declaration -DRX3_ROOT_PATH="\"$R\"" $(pkg-config --cflags freetype2 libdrm) \
    -o /out/rx3-fb-present fb-present.c $(pkg-config --libs freetype2 libdrm) -lm
gcc -O2 -Werror=implicit-function-declaration -DRX3_ROOT_PATH="\"$R\"" -o /out/rx3-touch-bridge touch-bridge.c
chown "$OWNER" /out/rx3-fb-present /out/rx3-touch-bridge'
echo "build-hostbin: rebuilt $BASE/hostbin/rx3-fb-present and rx3-touch-bridge"
