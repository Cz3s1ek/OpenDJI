#!/usr/bin/env bash
# Build and test the M7 USB-path prototype: host unit tests, an M7
# freestanding compile check, and the aarch64 bench tool.
#
#   ./build.sh            # everything that the local toolchain allows
#   ./build.sh host       # host tests only
#   ./build.sh m7         # Cortex-M7 compile check only
#   ./build.sh aarch64    # s2_usb_bench only
#
# Output goes to ./build (gitignored) so nothing lands in /tmp.
set -euo pipefail
cd "$(dirname "$0")"

OUT="build"
mkdir -p "$OUT"
HOST_CC="${HOST_CC:-gcc}"
have() { command -v "$1" >/dev/null 2>&1; }

run_host() {
    if ! have "$HOST_CC"; then echo "skip host: no $HOST_CC" >&2; return 0; fi
    echo "== host unit tests"
    "$HOST_CC" -O2 -Wall -Wextra -I. trb.c  test_trb.c  -o "$OUT/test_trb"
    "$OUT/test_trb"
    "$HOST_CC" -O2 -Wall -Wextra -I. urbq.c trb.c test_urbq.c -o "$OUT/test_urbq"
    "$OUT/test_urbq"
}

run_m7() {
    local cc=""
    if have arm-none-eabi-gcc; then cc="arm-none-eabi-gcc"
    elif have clang; then cc="clang --target=arm-none-eabi -fuse-ld=lld"
    else echo "skip m7: no arm-none-eabi-gcc or clang" >&2; return 0; fi
    echo "== Cortex-M7 freestanding compile check"
    # shellcheck disable=SC2086
    $cc -mcpu=cortex-m7 -mthumb -Os -ffreestanding -fno-builtin -Wall -Wextra \
        -c trb.c  -o "$OUT/trb_m7.o"
    # shellcheck disable=SC2086
    $cc -mcpu=cortex-m7 -mthumb -Os -ffreestanding -fno-builtin -Wall -Wextra \
        -c urbq.c -o "$OUT/urbq_m7.o"
    if have arm-none-eabi-size; then arm-none-eabi-size "$OUT"/trb_m7.o "$OUT"/urbq_m7.o; fi
}

run_aarch64() {
    if ! have clang; then echo "skip aarch64: no clang" >&2; return 0; fi
    echo "== aarch64 bench tool"
    # The default GNU ld may only know x86_64 emulation; fall back to lld, which
    # targets aarch64 regardless of the host linker.
    local ldflag=""
    if have ld.lld || have lld; then ldflag="-fuse-ld=lld"; fi
    # shellcheck disable=SC2086
    clang --target=aarch64-linux-gnu -mcpu=cortex-a53 -O2 -Wall -Wextra \
        -fno-stack-protector -nostdlib -nostdinc -fno-builtin -static $ldflag \
        -Wl,--build-id=none -Wl,-z,noseparate-code -Wl,-z,max-page-size=4096 \
        -o "$OUT/s2_usb_bench" s2_usb_bench.c
    ls -l "$OUT/s2_usb_bench"
}

case "${1:-all}" in
    host)    run_host ;;
    m7)      run_m7 ;;
    aarch64) run_aarch64 ;;
    all)     run_host; run_m7; run_aarch64 ;;
    *)       echo "usage: $0 [host|m7|aarch64|all]" >&2; exit 2 ;;
esac
echo "OK"
