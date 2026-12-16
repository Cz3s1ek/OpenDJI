#!/usr/bin/env bash
# Host launcher. Stage first, keep the timed replay and all logs on the N3.
set -euo pipefail
if (( $# < 3 )); then
    echo "usage: $0 input.s8 new-output.log daemon [daemon ...]" >&2
    exit 2
fi
input=$1 out=$2
shift 2
[[ ! -e "$out" && $(wc -c <"$input") == 15375360 ]]
for exe; do
    for mode in --verify-ap8 --bench-ap8 --pace-ap8; do
        grep -aq -- "$mode" "$exe" || { echo "$exe lacks $mode" >&2; exit 2; }
    done
done
# Several N3 units can report the same serial. Lock all commands, including
# cleanup, to one adb transport. Fail closed if selection is ambiguous.
mapfile -t ids < <(adb devices -l | awk '$2=="device" {for(i=3;i<=NF;i++) if ($i~/^transport_id:/) print substr($i,14)}')
id=${ODJI_ADB_TRANSPORT:-}
if [[ -z "$id" && ${#ids[@]} == 1 ]]; then id=${ids[0]}; fi
if [[ ! $id =~ ^[0-9]+$ || " ${ids[*]} " != *" $id "* ]]; then
    echo "Select one connected ODJI_ADB_TRANSPORT from adb devices -l" >&2
    exit 2
fi
device_adb() { adb -t "$id" "$@"; }
[[ $(device_adb shell getprop ro.product.device) == e3t_zv300 ]]
dir=$(device_adb shell mktemp -d /data/local/tmp/n3replay.XXXXXXXX)
[[ $dir =~ ^/data/local/tmp/n3replay\.[[:alnum:]]{8}$ ]]
trap 'device_adb shell "cd $dir && rm -f bench.* input.s8 results.log && rmdir $dir"' EXIT
device_adb push -q "$input" "$dir/input.s8"
i=0
for exe; do
    device_adb push -q "$exe" "$dir/bench.$i"
    i=$((i+1))
done
rc=0
device_adb shell "cd $dir && chmod 700 bench.* && sh -s" <<'DEVICE' || rc=$?
set -eu
exec >results.log 2>&1
getprop ro.build.version.incremental
wc -c input.s8
for pass in verify-ap8 bench-ap8 bench-ap8 bench-ap8; do
    for exe in ./bench.*; do
        printf '%s %s ' "$exe" "$pass"
        "$exe" "--$pass" <input.s8
    done
done
./bench.0 --pace-ap8 <input.s8
DEVICE
device_adb pull -q "$dir/results.log" "$out"
exit "$rc"
