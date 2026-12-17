#!/system/bin/sh
# usb_adb.sh v2 - switch the USB gadget to the adb composition (fast path).
#
# v2 changes vs the 2026-11-29 version (analysis/perma-root-survival-2026-11-30.md):
#   * checks whether adb is already up FIRST and exits - v1 unconditionally
#     did setprop none (UDC unbind = 2-3s USB dropout that kills a live
#     adbd/RNDIS session) even when nothing needed changing.
#   * drops the "none" phase: init's on property:sys.usb.config=rndis,...,adb
#     trigger does start-adbd + wait ep2 (5s) + relink + UDC write in one
#     property change; the boot composition is a subset of the target one.
#   * drops the adb kill-server / pkill adbd block: adbd is 'disabled' at
#     boot on this build (init.e3t.usb.rc), nothing holds the smartsocket
#     in the boot path.
#   * poll loop 25x1s -> 50x0.25s (measured: adbd is up ~1-1.5s after the
#     setprop; the old loop only ever cost time on failure).
#
# Persisted state after success: init.svc.adbd=running, sys.usb.state=$USBADB.
# Auto-reverts to the non-adb composition on failure (single setprop, no
# none-phase on the revert either).

LOG=/data/dji/usb_adb.log
USBADB=rndis,mass_storage,bulk,acm,adb
USBNOADB=rndis,mass_storage,bulk,acm

ts() { date "+%H:%M:%S.$(date +%N | cut -c1-3)"; }

echo "=== $(date) usb_adb v2 start (uptime $(cut -d. -f1 /proc/uptime)s) ===" >> "$LOG"

# Root adbd (gives the u:r:su:s0 shell domain) + tcp listener.
setprop service.adb.root 1
setprop service.adb.tcp.port 5555

# 0) Already up? "force" skips this check on the first run after boot.
#    Properties may report adb before the host sees the interface again.
FORCE=0
[ "$1" = "force" ] && FORCE=1
st=$(getprop init.svc.adbd)
us=$(getprop sys.usb.state)
if [ "$FORCE" = "0" ] && [ "$st" = "running" ] && [ "$us" = "$USBADB" ] && [ -e /dev/usb-ffs/adb/ep2 ]; then
    echo "$(ts) already up (adbd=$st usb=$us); nothing to do" >> "$LOG"
    exit 0
fi

# 1) UDC cycle. Init relinks the gadget only after the configuration unbinds.
#    On 2026-11-30, setprop alone left the bus descriptors unchanged
#    and the host still lacked the adb interface.
setprop sys.usb.config none
sleep 1
setprop sys.usb.config "$USBADB"

# 2) fast poll, 15s budget.
i=0
ok=0
while [ "$i" -lt 50 ]; do
    st=$(getprop init.svc.adbd)
    us=$(getprop sys.usb.state)
    if [ "$st" = "running" ] && [ "$us" = "$USBADB" ] && [ -e /dev/usb-ffs/adb/ep2 ]; then
        ok=1
        break
    fi
    sleep 0.25
    i=$((i + 1))
done

if [ -e /dev/usb-ffs/adb/ep2 ]; then ep2=yes; else ep2=no; fi
echo "$(ts) adbd=$st usb_state=$us ep2=$ep2 ok=$ok polls=$i" >> "$LOG"

# 3) revert on failure (direct setprop; no none-phase needed).
if [ "$ok" != "1" ]; then
    echo "$(ts) adb composition failed; reverting to $USBNOADB" >> "$LOG"
    setprop sys.usb.config "$USBNOADB"
    sleep 2
    echo "$(ts) revert state=$(getprop sys.usb.state) adbd=$(getprop init.svc.adbd)" >> "$LOG"
fi

echo "=== $(date) usb_adb v2 end ===" >> "$LOG"
