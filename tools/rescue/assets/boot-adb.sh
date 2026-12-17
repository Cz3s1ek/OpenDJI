#!/system/bin/sh
# boot-adb.sh v2 - perma-ADB boot action (fast + robust variant, 2026-11-30).
#
# Runs as uid 0 in u:r:dji_services:s0 from the stock sys_perf_monitor hook
# (busybox tar -zvcf ... -C <dir> <filename> with an unquoted filename).
#
# v2 changes vs the 2026-11-29 version (analysis/perma-root-survival-2026-11-30.md):
#   * re-arms hook files BEFORE any guard  — the compressor consumes one hook
#     per pass; v1 re-armed only after unguarded runs, so after a guarded run
#     (bootid/late) the count could fall below 4 and the compress band would
#     stop landing on hooks -> no fire on the NEXT boot (this is exactly what
#     happened on the 2026-11-30 09:36 boot).
#   * arms ALL FOUR flight dirs (/blackbox/system/sys_perf/0..3) because the
#     monitor rotates the current dir mod 4 at every boot and packs the
#     previous one at startup (without executing it).
#   * skip-and-mark path when adb is already up (no USB churn).
#   * late window raised 600s -> 1800s (compressor release is gated by
#     /sys/kernel/debug/cpumon/ktop_enable, measured ~500s on one cold boot).
#
# Persistent state:
#   /data/dji/usb_adb.sh      USB switch script (v2)
#   /data/dji/perma.log       log
#   /data/dji/perma_ok        present after a successful adb switch
#   /data/dji/perma_bootid    last boot id that ran the switch
#   /data/dji/perma_off       kill switch; if present, do nothing at all

LOG=/data/dji/perma.log
USB=/data/dji/usb_adb.sh
HOOKBASE=/blackbox/system/sys_perf
USBADB=rndis,mass_storage,bulk,acm,adb
LATE=1800

mkdir -p /data/dji 2>/dev/null

rearm() {
    d=0
    while [ "$d" -le 3 ]; do
        # Tar archives in an active directory displace hooks in the
        # compressor's sort order. On 2026-11-30, five archives caused
        # all four hooks to be deleted before any ran. Clean up archives first.
        rm -f "$HOOKBASE/$d"/ktop.log.*.tar.gz 2>/dev/null
        i=1
        while [ "$i" -le 4 ]; do
            touch "$HOOKBASE/$d/ktop.log.999990${i};x=\${PATH:0:1};sh \${x}data\${x}dji\${x}boot-adb.sh" 2>/dev/null
            i=$((i + 1))
        done
        d=$((d + 1))
    done
}

if [ -f /data/dji/perma_off ]; then
    echo "=== $(date) boot-adb uptime=$(cut -d. -f1 /proc/uptime): disabled by /data/dji/perma_off" >> "$LOG"
    exit 0
fi

# Re-arm FIRST. Every pass consumes one hook file; the guards below must not
# leave the next boot unarmed.
rearm

up=$(cut -d. -f1 /proc/uptime)
echo "=== $(date) boot-adb uptime=$up ===" >> "$LOG"

# PWM-buzzer mute UI (persistent, idempotent, self-healing). Started in this
# domain (u:r:dji_services:s0) so DCS/O4 keeps working; a UI launched from the
# adb `su` domain loses the link. Backgrounded so the USB switch below is not
# delayed. mute-ui.sh is a no-op when our UI is already up and marks one
# switch per boot; kill switch: /data/dji/mute_ui_off.
if [ -f /data/dji/mute-ui.sh ]; then
    mkdir -p /data/local/tmp/odji 2>/dev/null
    echo "mute-ui hook: launching (uptime=$up)" >> "$LOG"
    setsid sh /data/dji/mute-ui.sh >> /data/local/tmp/odji/mute-ui.log 2>&1 </dev/null &
fi

# One forced USB toggle per boot_id. The host may lack the adb interface
# even when sys.usb.state=adb. A marker tracks each boot.
bootid=$(cat /proc/sys/kernel/random/boot_id 2>/dev/null)
sw_mark="/data/dji/usb_switched_${bootid}"
if [ -n "$bootid" ] && [ ! -f "$sw_mark" ]; then
    sh /data/dji/usb_adb.sh force >> "$LOG" 2>&1
    if [ "$(getprop init.svc.adbd)" = "running" ] && \
       [ "$(getprop sys.usb.state)" = "$USBADB" ]; then
        touch "$sw_mark"
        echo "forced USB switch OK (marker $sw_mark)" >> "$LOG"
    else
        echo "forced USB switch FAILED" >> "$LOG"
    fi
fi

# Already fine? Mark and leave (also covers repeated fires: 5s scan cadence).
st=$(getprop init.svc.adbd)
us=$(getprop sys.usb.state)
if [ "$st" = "running" ] && [ "$us" = "$USBADB" ] && [ -e /dev/usb-ffs/adb/ep2 ]; then
    bootid=$(cat /proc/sys/kernel/random/boot_id 2>/dev/null)
    [ -n "$bootid" ] && echo "$bootid" > /data/dji/perma_bootid
    echo "already OK (adbd=$st usb=$us)" >> "$LOG"
    exit 0
fi

if [ "$up" -ge "$LATE" ]; then
    echo "late trigger (${up}s); hooks re-armed, skipping switch" >> "$LOG"
    exit 0
fi

if [ ! -f "$USB" ]; then
    echo "missing $USB" >> "$LOG"
    exit 1
fi

sh "$USB" >> "$LOG" 2>&1
st=$(getprop init.svc.adbd)
us=$(getprop sys.usb.state)
echo "adbd=$st usb=$us" >> "$LOG"

if [ "$st" = "running" ] && [ "$us" = "$USBADB" ]; then
    touch /data/dji/perma_ok
    bootid=$(cat /proc/sys/kernel/random/boot_id 2>/dev/null)
    [ -n "$bootid" ] && echo "$bootid" > /data/dji/perma_bootid
    echo "perma-adb OK" >> "$LOG"
else
    echo "adb switch did not stick; hooks re-armed, will retry on next fire" >> "$LOG"
fi

echo "=== $(date) boot-adb end ===" >> "$LOG"
