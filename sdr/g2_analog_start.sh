#!/usr/bin/env bash
# g2_analog_start.sh — One-command launcher for DJI Goggles 2 (ZV900 / Pigeon)
# internal 5.8 GHz SDR + Route C VIDEO0 analog video pipeline.
#
# Receive-only, zero /system or /vendor writes, zero OTP/efuse writes.
#
# Usage:
#   ./sdr/g2_analog_start.sh --vendor-dir <pigeon_fw_dir> --ogs-path <ogs_dir>
#   ./sdr/g2_analog_start.sh --skip-bringup --freq 5804 --std ntsc
#   ./sdr/g2_analog_start.sh --status
#   ./sdr/g2_analog_start.sh --stop    # Graceful stop + 100% stock restore

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
ADB="${ADB:-adb}"
MODE="start"
SKIP_BRINGUP=0
FREQ_MHZ=5804
STD="ntsc"
HALVES=120
ROUTE="sdr-view"
USE_7M68=0
LOCK_ALL_TABLES=0
STAGE_DIR="${ODJI_STAGE_DIR:-/data/local/tmp}"
ODJI_DIR="${ODJI_DIR:-$STAGE_DIR/odji}"
VENDOR_DIR="${PIGEON_VENDOR_DIR:-}"
OGS_PATH="${OGS_PATH:-}"
KEY_HEX="${PIGEON_TBIE_KEY:-}"
OUT_IMGS="${PIGEON_OUT_IMGS:-/tmp/pigeon_analog_imgs}"

need_arg() {
    if [ $# -lt 2 ] || [ -z "$2" ]; then
        echo "Option $1 requires a value" >&2
        exit 2
    fi
}

while [ $# -gt 0 ]; do
    case "$1" in
        --start)        MODE="start"; shift ;;
        --stop|--restore) MODE="stop"; shift ;;
        --status)       MODE="status"; shift ;;
        --skip-bringup) SKIP_BRINGUP=1; shift ;;
        --freq)         need_arg "$1" "${2:-}"; FREQ_MHZ="$2"; shift 2 ;;
        --std)          need_arg "$1" "${2:-}"; STD="$2"; shift 2 ;;
        --halves)       need_arg "$1" "${2:-}"; HALVES="$2"; shift 2 ;;
        --route)        need_arg "$1" "${2:-}"; ROUTE="$2"; shift 2 ;;
        --7m68)         USE_7M68=1; shift ;;
        --lock-all-tables) LOCK_ALL_TABLES=1; shift ;;
        --vendor-dir)   need_arg "$1" "${2:-}"; VENDOR_DIR="$2"; shift 2 ;;
        --ogs-path)     need_arg "$1" "${2:-}"; OGS_PATH="$2"; shift 2 ;;
        --key-hex)      need_arg "$1" "${2:-}"; KEY_HEX="$2"; shift 2 ;;
        --out-imgs)     need_arg "$1" "${2:-}"; OUT_IMGS="$2"; shift 2 ;;
        -h|--help)
            sed -n '2,15p' "$0"
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            exit 1
            ;;
    esac
done

adb_sh() {
    $ADB shell "$@"
}

find_pigeon_dev() {
    adb_sh 'for d in /sys/bus/usb/devices/*; do
        [ -f "$d/idVendor" ] || continue
        if [ "$(cat "$d/idVendor" 2>/dev/null)" = "2ca3" ] && [ "$(cat "$d/idProduct" 2>/dev/null)" = "5002" ]; then
            printf "/dev/bus/usb/%03d/%03d\n" "$(cat "$d/busnum")" "$(cat "$d/devnum")"
            break
        fi
    done' | tr -d '\r\n'
}

if [ "$MODE" = "status" ]; then
    echo "=== Pigeon USB & ADB (2ca3:5002) ==="
    adb_sh 'for d in /sys/bus/usb/devices/2-1:1.*; do
        [ -f "$d/bInterfaceClass" ] || continue
        echo "$(basename "$d"): $(cat "$d/bInterfaceClass")/$(cat "$d/bInterfaceSubClass")/$(cat "$d/bInterfaceProtocol")"
    done 2>/dev/null || true'
    echo "=== analog.status ==="
    adb_sh "cat $ODJI_DIR/analog.status 2>/dev/null || echo '(none)'"
    echo "=== g2-video0.log ==="
    adb_sh "tail -n 10 $ODJI_DIR/g2-video0.log 2>/dev/null || echo '(none)'"
    echo "=== pigeon-daemon.log (tail) ==="
    adb_sh "tail -n 10 $ODJI_DIR/pigeon-daemon.log 2>/dev/null || echo '(none)'"
    exit 0
fi

if [ "$MODE" = "stop" ]; then
    DEV="$(find_pigeon_dev || true)"
    if [ -n "$DEV" ]; then
        echo "[1/3] Stopping Pigeon pigeon_iq_tx gracefully while daemon drains..."
        adb_sh "$STAGE_DIR/pigeon_adb $DEV 'touch /tmp/pigeon_stop; i=0; while [ \$i -lt 30 ]; do ps | grep -q \"[p]igeon_iq_tx\" || break; sleep 0.1; i=\$((i+1)); done' 2>/dev/null || true"
    fi
    echo "[2/3] Stopping pigeon_sdr_daemon..."
    adb_sh "echo stop > $ODJI_DIR/analog.cmd 2>/dev/null || true; sleep 0.4; for p in \$(pidof pigeon_sdr_daemon 2>/dev/null); do kill -9 \$p 2>/dev/null || true; done"
    echo "[3/3] Restoring 100% stock Pigeon & stock dji_glasses..."
    python3 "$SCRIPT_DIR/pigeon_bringup.py" --restore
    adb_sh "stop dji_glasses 2>/dev/null || true; pkill -x dji_glasses 2>/dev/null || true; setprop dji.glasses_service 0; sleep 0.5; setprop dji.glasses_service 1; start dji_glasses 2>/dev/null || true"
    echo "Stock restore complete."
    exit 0
fi

# --- MODE: start ---
if [ "$SKIP_BRINGUP" -eq 0 ]; then
    if [ -z "$VENDOR_DIR" ]; then
        echo "ERROR: --vendor-dir <dir> (holding stock normal.img, cp.img, info.img) is required unless --skip-bringup is set" >&2
        exit 2
    fi
    if [ ! -f "$SCRIPT_DIR/pigeon_rta7_hook.bin" ]; then
        sh "$SCRIPT_DIR/build.sh"
    fi
    key_args=()
    if [ -n "$KEY_HEX" ]; then
        key_args+=(--key-hex "$KEY_HEX")
    elif [ -n "$OGS_PATH" ]; then
        key_args+=(--ogs-path "$OGS_PATH")
    fi
    if [ "$LOCK_ALL_TABLES" -eq 1 ]; then
        key_args+=(--lock-all-tables)
    fi
    echo "[1/5] Building volatile plaintext Pigeon images (freq=${FREQ_MHZ} MHz)..."
    python3 "$REPO_ROOT/tools/pigeon/pigeon_patch_analog.py" \
        --vendor-dir "$VENDOR_DIR" \
        --hook-bin "$SCRIPT_DIR/pigeon_rta7_hook.bin" \
        --freq "$FREQ_MHZ" \
        --out-dir "$OUT_IMGS" \
        "${key_args[@]}"

    echo "[2/5] Booting volatile Pigeon via LK (--keepalive, NO modem-pub_key)..."
    adb_sh "for p in \$(pidof pigeon_sdr_daemon 2>/dev/null); do kill -9 \$p 2>/dev/null || true; done"
    python3 "$SCRIPT_DIR/pigeon_bringup.py" \
        --normal "$OUT_IMGS/normal_adb_plain.img" \
        --cp "$OUT_IMGS/cp_analog_plain.img" \
        --info "$OUT_IMGS/info_plain.img" \
        --keepalive
else
    echo "[1-2/5] Skipping Pigeon bringup (--skip-bringup)..."
fi

for f in pigeon_adb pigeon_sdr_daemon pigeon_iq_tx; do
    if [ ! -f "$SCRIPT_DIR/$f" ]; then
        sh "$SCRIPT_DIR/build.sh"
        break
    fi
done

DEV="$(find_pigeon_dev)"
if [ -z "$DEV" ]; then
    echo "ERROR: Pigeon 2ca3:5002 not found on USB" >&2
    exit 1
fi

echo "[3/5] Deploying E3T helpers and UI mods to $STAGE_DIR & $ODJI_DIR..."
adb_sh "mkdir -p $ODJI_DIR/mods"
$ADB push "$SCRIPT_DIR/pigeon_adb" "$STAGE_DIR/pigeon_adb" >/dev/null
$ADB push "$SCRIPT_DIR/pigeon_sdr_daemon" "$STAGE_DIR/pigeon_sdr_daemon" >/dev/null
adb_sh "chmod 755 $STAGE_DIR/pigeon_adb $STAGE_DIR/pigeon_sdr_daemon"

for so in libodji_loader.so; do
    [ -f "$REPO_ROOT/mods/build/$so" ] && $ADB push "$REPO_ROOT/mods/build/$so" "$ODJI_DIR/$so" >/dev/null
done
$ADB push "$REPO_ROOT/mods/build/mod_display_hook.so" "$ODJI_DIR/mods/mod_display_hook.so" >/dev/null
if [ "$ROUTE" = "video0" ]; then
    $ADB push "$REPO_ROOT/mods/build/mod_g2_video0.so" "$ODJI_DIR/mods/mod_g2_video0.so" >/dev/null
    adb_sh "rm -f $ODJI_DIR/mods/mod_sdr_view.so $ODJI_DIR/g2-fullscreen && chmod 755 $ODJI_DIR/mods/mod_display_hook.so $ODJI_DIR/mods/mod_g2_video0.so"
else
    $ADB push "$REPO_ROOT/mods/build/mod_sdr_view.so" "$ODJI_DIR/mods/mod_sdr_view.so" >/dev/null
    adb_sh "rm -f $ODJI_DIR/mods/mod_g2_video0.so && touch $ODJI_DIR/g2-fullscreen && chmod 755 $ODJI_DIR/mods/mod_display_hook.so $ODJI_DIR/mods/mod_sdr_view.so"
fi

DAEMON_RATE_FLAG=""
TX_RATE_ARG=""
if [ "$USE_7M68" -eq 1 ]; then
    DAEMON_RATE_FLAG="--7m68"
    TX_RATE_ARG="7m"
fi

echo "[4/5] Starting pigeon_sdr_daemon (-d --${STD} ${DAEMON_RATE_FLAG} --freq ${FREQ_MHZ}) and Pigeon pigeon_iq_tx ${HALVES} ${TX_RATE_ARG}..."
adb_sh "for p in \$(pidof pigeon_sdr_daemon 2>/dev/null); do kill -9 \$p 2>/dev/null || true; done"
adb_sh "$STAGE_DIR/pigeon_sdr_daemon -d --${STD} ${DAEMON_RATE_FLAG} --freq ${FREQ_MHZ} $DEV"

B64="$(base64 -w0 "$SCRIPT_DIR/pigeon_iq_tx")"
adb_sh "$STAGE_DIR/pigeon_adb $DEV 'touch /tmp/pigeon_stop; sleep 0.4; rm -f /tmp/tx.b64 /tmp/pigeon_iq_tx /tmp/pigeon_stop /tmp/iq_tx.log'"
pos=0; len=${#B64}
while [ "$pos" -lt "$len" ]; do
    chunk="${B64:$pos:1600}"
    adb_sh "$STAGE_DIR/pigeon_adb $DEV 'printf %s $chunk >> /tmp/tx.b64'" >/dev/null
    pos=$((pos + 1600))
done
adb_sh "$STAGE_DIR/pigeon_adb $DEV 'busybox base64 -d /tmp/tx.b64 > /tmp/pigeon_iq_tx && chmod +x /tmp/pigeon_iq_tx && busybox nohup /tmp/pigeon_iq_tx $HALVES $TX_RATE_ARG >/tmp/iq_tx.log 2>&1 </dev/null &'"

echo "[5/5] Restarting dji_glasses with volatile Route=${ROUTE}..."
adb_sh "setprop dji.glasses_service 0; stop dji_glasses 2>/dev/null || true; pkill -x dji_glasses 2>/dev/null || true; rm -f $ODJI_DIR/g2-video0.log $ODJI_DIR/sdr-view.log $ODJI_DIR/display-hook.state $ODJI_DIR/glasses.log; sleep 0.5; setsid env LD_PRELOAD=$ODJI_DIR/libodji_loader.so:$ODJI_DIR/mods/mod_display_hook.so ODJI_MODS_DIR=$ODJI_DIR/mods /system/bin/dji_glasses -g -f </dev/null >$ODJI_DIR/glasses.log 2>&1 &"
sleep 4
"$0" --status
