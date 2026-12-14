#!/bin/sh
set -eu
cd "$(dirname "$0")"
OUT="${OUT:-../../build}"
mkdir -p "$OUT"
if command -v aarch64-linux-android28-clang >/dev/null 2>&1; then
    aarch64-linux-android28-clang -O2 -Wall -Wextra -fPIC -fvisibility=hidden \
        -I../.. -shared -o "$OUT/mod_g2_video0.so" g2_video0.c
elif docker image inspect opendji-mods-builder >/dev/null 2>&1; then
    REPO_ROOT="$(cd ../../.. && pwd)"
    OUT_DIR="$(cd "$OUT" && pwd)"
    docker run --rm -v "$REPO_ROOT/mods":/src -v "$REPO_ROOT/sdr":/sdr -v "$OUT_DIR":/out opendji-mods-builder \
        sh -c 'aarch64-linux-android28-clang -O2 -Wall -Wextra -fPIC \
               -fvisibility=hidden -I/src -I/sdr -shared \
               -o /out/mod_g2_video0.so \
               /src/mods/g2-video0/g2_video0.c'
else
    echo "no NDK and no opendji-mods-builder image; running host syntax check only" >&2
    gcc -fsyntax-only -I../.. -DODJI_G2_VIDEO0_TEST -Wall -Wextra g2_video0.c
    exit 0
fi
file "$OUT/mod_g2_video0.so"
