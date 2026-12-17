#!/bin/sh
# rc_watch.sh — watch Goggles 3 logs on disk for RC and Motion events.
#
# Background (findings/protocol/g3-mb-route-map.md): the LSM hides DJI
# services from the adb context. Their live logs remain readable under
# /blackbox/system/. Each second gfsk_agent polls the peer RC
# ("gfsk_link_mgr_query_peer_rc_info") and wlm receives the "pigeon" state.
# These logs show when an RC-N3 or Motion 3 powers on or pairs.
#
# On the device: sh /data/local/tmp/rc_watch.sh [seconds]
# From the host: adb shell 'sh /data/local/tmp/rc_watch.sh 600'
SECS=${1:-600}
LOG=/blackbox/system/system.log
UPG=/blackbox/system/upgrade.log

tail -n 0 -f "$LOG" 2>/dev/null | toybox grep --line-buffered -iE \
  'pigeon|peer_rc|pair|controller.*(connect|bind|link)|gfsk.*(state|link)|rc_link|remote.?controller' \
  > /data/local/tmp/rc_events.log &
WATCH=$!

tail -n 0 -f "$UPG" 2>/dev/null | toybox grep --line-buffered -iE \
  'register to|upgrade.*start|ota|file_trans' >> /data/local/tmp/rc_events.log &

sleep "$SECS"
kill $WATCH 2>/dev/null
echo "== Captured in /data/local/tmp/rc_events.log:"
toybox cat /data/local/tmp/rc_events.log 2>/dev/null | toybox head -40
