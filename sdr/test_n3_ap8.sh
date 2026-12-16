#!/usr/bin/env bash
# Host-only. Run the actual freestanding daemon on file input under QEMU.
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
gcc -O3 -Wall -Wextra -DODJI_FM_CVBS_TEST fm_cvbs_demod.c rx_diversity.c test_fm_cvbs.c -lm -o "$tmp/gen"
build_daemon() {
    local exe=$1
    shift
    clang --target=aarch64-linux-gnu -mcpu=cortex-a53 -mtune=cortex-a55 -O3 \
        -Wall -Wextra -fno-stack-protector -ffreestanding -fno-builtin \
        -nostdlib -static -fuse-ld=lld "$@" -o "$tmp/$exe" \
        s2_sdr_daemon.c fm_cvbs_demod.c analog_routes.c rx_diversity.c
}
build_daemon scalar
build_daemon parallel -DODJI_CVBS_NEON -DODJI_CVBS_WORKER

for signal in fixture noisy pal; do
    "$tmp/gen" --ap8-"$signal" > "$tmp/input"
    expected=9
    if [[ $signal == fixture ]]; then expected=59; fi
    reference=
    window_reference=
    for exe in scalar parallel; do
        for mode in --verify-ap8 --verify-ap8-buffered; do
            result=$(timeout 90 qemu-aarch64 "$tmp/$exe" "$mode" < "$tmp/input") ||
                { echo "$signal $exe $mode FAILED $result" >&2; exit 1; }
            echo "$signal $exe $mode $result"
            [[ $result == *"fields=$expected published=$expected last_id=$expected color_locked=1 vsync=$((expected+1)) "* ]]
            [[ $result == *" id_errors=0 hash="* ]]
            signature=${result##* colors=}
            if [[ -z $reference ]]; then reference=$signature; fi
            [[ $signature == "$reference" ]]
        done

        # A discontinuity at every 1.5 MiB command can leave insufficient
        # rows for a valid field. Never count such a loss as an ID error.
        result=$(timeout 90 qemu-aarch64 "$tmp/$exe" --verify-ap8-windows < "$tmp/input") ||
            { echo "$signal $exe windows FAILED $result" >&2; exit 1; }
        echo "$signal $exe windows $result"
        [[ $result =~ fields=([0-9]+)\ published=([0-9]+)\ last_id=([0-9]+) ]]
        fields=${BASH_REMATCH[1]}
        minimum=$expected
        if [[ $signal == fixture ]]; then minimum=56; fi
        (( fields >= minimum && fields <= expected &&
           fields == BASH_REMATCH[2] && fields == BASH_REMATCH[3] ))
        [[ $result == *"color_locked=1 vsync=$((expected+1)) "* && $result == *" id_errors=0 hash="* ]]
        signature="$fields ${result##* colors=}"
        if [[ -z $window_reference ]]; then window_reference=$signature; fi
        [[ $signature == "$window_reference" ]]
    done
done
