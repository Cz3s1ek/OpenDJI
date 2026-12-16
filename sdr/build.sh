#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

# Scratch directory for host-suite binaries and the offline dumps.  Defaults to
# .build; override with ODJI_BUILD_TMP when /tmp is a small tmpfs (the offline I/Q
# dumps are several MB each and a full /tmp makes the suite fail for reasons that
# have nothing to do with the code).
mkdir -p "${ODJI_BUILD_TMP:-.build}"
BUILD_TMP=$(mktemp -d "${ODJI_BUILD_TMP:-.build}/sdr.XXXXXXXX")
export TMPDIR="$(realpath "$BUILD_TMP")"
trap 'rm -rf -- "$BUILD_TMP"' EXIT

# ODJI_FAST_MATH=1 adds -ffast-math to the E3T daemon and the host suite.
# Measured ~15-20% on the demod with PSNR unchanged; off by default so the
# shipped binary keeps strict IEEE semantics unless the operator opts in.
MATH_FLAG=""
[ -n "${ODJI_FAST_MATH:-}" ] && MATH_FLAG="-ffast-math"
# ODJI_LTO=1 links the daemon with LTO (inlines the demod into the daemon;
# ~231 KB vs ~195 KB).  -Wl,-u,c_main keeps the naked _start reference.
LTO_FLAG=""
[ -n "${ODJI_LTO:-}" ] && LTO_FLAG="-flto -fuse-ld=lld -Wl,-u,c_main"
# ODJI_PGO=<profdata> applies a host-generated profile to the demod.
PGO_FLAG=""
[ -n "${ODJI_PGO:-}" ] && PGO_FLAG="-fprofile-instr-use=${ODJI_PGO}"
# ODJI_M7_DCACHE=1 compiles the M7 D-cache window into the AP hooks (a3 bit 25
# of CMD_IQ_DEMOD_S8 / CMD_IQ_STREAM_*).  The streaming ring then has to live in
# the quiet 512 KiB at 0x73340000; on G3 targets that is only true when this
# flag is set (see the override in s2_ap_hook.c).  Off by default: the shipped
# hooks run with the core's D-cache disabled, exactly like stock.
DCACHE_FLAG=""
[ "${ODJI_M7_DCACHE:-0}" = 1 ] && DCACHE_FLAG="-DODJI_M7_DCACHE=1"
# Matched raw bench binaries only. Ordinary readers require exact payloads.
RAW_STATS_FLAG=""
[ "${ODJI_RAW_STATS_TAIL:-0}" = 1 ] && RAW_STATS_FLAG="-DODJI_RAW_STATS_TAIL=1"

CFLAGS="-mcpu=cortex-m7 -mthumb -Os -ffreestanding -fno-builtin -nostdlib -Wall -Wextra $DCACHE_FLAG $RAW_STATS_FLAG"

if command -v arm-none-eabi-gcc >/dev/null 2>&1; then
    ARM_CC="arm-none-eabi-gcc"
    ARM_OBJCOPY="arm-none-eabi-objcopy"
    ARM_NM="arm-none-eabi-nm"
elif command -v clang >/dev/null 2>&1 && command -v llvm-objcopy >/dev/null 2>&1; then
    ARM_CC="clang --target=arm-none-eabi -fuse-ld=lld"
    ARM_OBJCOPY="llvm-objcopy"
    ARM_NM="llvm-nm"
else
    echo "ERROR: need arm-none-eabi-gcc or clang+lld+llvm-objcopy for Cortex-M7 builds" >&2
    exit 1
fi

$ARM_CC $CFLAGS -T s2_sdr.ld s2_sdr_agent.c -o s2_sdr_agent.elf
$ARM_OBJCOPY -O binary s2_sdr_agent.elf s2_sdr_agent.bin
echo "Built s2_sdr_agent.bin ($(stat -c%s s2_sdr_agent.bin) bytes)"

$ARM_CC $CFLAGS -T s2_ap_hook.ld s2_ap_hook.c fm_fe_m7.c fm_sync_detect.c -o s2_ap_hook.elf
$ARM_OBJCOPY -O binary s2_ap_hook.elf s2_ap_hook.bin
echo "Built s2_ap_hook.bin ($(stat -c%s s2_ap_hook.bin) bytes)"

# Check entry symbol is exact 0x00051000
$ARM_NM s2_ap_hook.elf | grep -E "odji_omc_hook|odji_sdr_task|__bss"

$ARM_CC $CFLAGS -DTARGET_G3_1400 -T s2_ap_hook.ld s2_ap_hook.c fm_fe_m7.c fm_sync_detect.c -o s2_ap_hook_g3.elf

$ARM_OBJCOPY -O binary s2_ap_hook_g3.elf s2_ap_hook_g3.bin
echo "Built s2_ap_hook_g3.bin ($(stat -c%s s2_ap_hook_g3.bin) bytes)"

$ARM_NM s2_ap_hook_g3.elf | grep -E "odji_omc_hook|odji_sdr_task|__bss"

$ARM_CC $CFLAGS -DTARGET_G3_WM1695 -T s2_ap_hook.ld s2_ap_hook.c fm_fe_m7.c fm_sync_detect.c -o s2_ap_hook_g3_wm1695.elf
$ARM_OBJCOPY -O binary s2_ap_hook_g3_wm1695.elf s2_ap_hook_g3_wm1695.bin
echo "Built s2_ap_hook_g3_wm1695.bin ($(stat -c%s s2_ap_hook_g3_wm1695.bin) bytes)"

$ARM_NM s2_ap_hook_g3_wm1695.elf | grep -E "odji_omc_hook|odji_sdr_task|__bss"

# Transmit-path variant: same hook with the TXDFE guard lifted.
# ODJI_TX_ENABLE=1 ./build.sh builds s2_ap_hook_tx.bin / s2_ap_hook_g3_tx.bin / s2_ap_hook_g3_wm1695_tx.bin.
if [ -n "${ODJI_TX_ENABLE:-}" ]; then    $ARM_CC $CFLAGS -DODJI_TX_ENABLE -T s2_ap_hook.ld s2_ap_hook.c fm_fe_m7.c fm_sync_detect.c -o s2_ap_hook_tx.elf
    $ARM_OBJCOPY -O binary s2_ap_hook_tx.elf s2_ap_hook_tx.bin
    echo "Built s2_ap_hook_tx.bin ($(stat -c%s s2_ap_hook_tx.bin) bytes, TXDFE writable)"
    $ARM_CC $CFLAGS -DODJI_TX_ENABLE -DTARGET_G3_1400 -T s2_ap_hook.ld s2_ap_hook.c fm_fe_m7.c fm_sync_detect.c -o s2_ap_hook_g3_tx.elf
    $ARM_OBJCOPY -O binary s2_ap_hook_g3_tx.elf s2_ap_hook_g3_tx.bin
    echo "Built s2_ap_hook_g3_tx.bin ($(stat -c%s s2_ap_hook_g3_tx.bin) bytes, TXDFE writable)"
    $ARM_CC $CFLAGS -DODJI_TX_ENABLE -DTARGET_G3_WM1695 -T s2_ap_hook.ld s2_ap_hook.c fm_fe_m7.c fm_sync_detect.c -o s2_ap_hook_g3_wm1695_tx.elf
    $ARM_OBJCOPY -O binary s2_ap_hook_g3_wm1695_tx.elf s2_ap_hook_g3_wm1695_tx.bin
    echo "Built s2_ap_hook_g3_wm1695_tx.bin ($(stat -c%s s2_ap_hook_g3_wm1695_tx.bin) bytes, TXDFE writable)"
fi

# Bulk-class pool widening variant: CMD_USB_POOL a0=1 (widen) + 5 x 16 KiB of
# replacement DMA element buffers in .bss.  Off by default; the default image
# only carries the read-only CMD_USB_POOL report.
# ODJI_USB_POOL_WIDEN=1 ./build.sh builds s2_ap_hook_pool.bin (and the G3 pair).
if [ -n "${ODJI_USB_POOL_WIDEN:-}" ]; then
    $ARM_CC $CFLAGS -DODJI_USB_POOL_WIDEN=1 -T s2_ap_hook.ld s2_ap_hook.c fm_fe_m7.c fm_sync_detect.c -o s2_ap_hook_pool.elf
    $ARM_OBJCOPY -O binary s2_ap_hook_pool.elf s2_ap_hook_pool.bin
    echo "Built s2_ap_hook_pool.bin ($(stat -c%s s2_ap_hook_pool.bin) bytes, pool widen)"
    $ARM_NM s2_ap_hook_pool.elf | grep -E "odji_omc_hook|__bss"
    $ARM_CC $CFLAGS -DODJI_USB_POOL_WIDEN=1 -DTARGET_G3_1400 -T s2_ap_hook.ld s2_ap_hook.c fm_fe_m7.c fm_sync_detect.c -o s2_ap_hook_g3_pool.elf
    $ARM_OBJCOPY -O binary s2_ap_hook_g3_pool.elf s2_ap_hook_g3_pool.bin
    echo "Built s2_ap_hook_g3_pool.bin ($(stat -c%s s2_ap_hook_g3_pool.bin) bytes, pool widen)"
    $ARM_CC $CFLAGS -DODJI_USB_POOL_WIDEN=1 -DTARGET_G3_WM1695 -T s2_ap_hook.ld s2_ap_hook.c fm_fe_m7.c fm_sync_detect.c -o s2_ap_hook_g3_wm1695_pool.elf
    $ARM_OBJCOPY -O binary s2_ap_hook_g3_wm1695_pool.elf s2_ap_hook_g3_wm1695_pool.bin
    echo "Built s2_ap_hook_g3_wm1695_pool.bin ($(stat -c%s s2_ap_hook_g3_wm1695_pool.bin) bytes, pool widen)"
fi

# Cross-compile freestanding static aarch64 USB 3.0 client & SDR daemon for N3 E3T Linux
if command -v clang >/dev/null 2>&1; then
    AARCH64_LD=""
    if ! command -v aarch64-linux-gnu-ld >/dev/null 2>&1 && command -v ld.lld >/dev/null 2>&1; then
        AARCH64_LD="-fuse-ld=lld"
    fi
    AARCH64_FLAGS="--target=aarch64-linux-gnu -mcpu=cortex-a53 -O2 -Wall -Wextra -fno-stack-protector -nostdlib -nostdinc -fno-builtin -static $AARCH64_LD -Wl,--build-id=none -Wl,-z,noseparate-code -Wl,-z,max-page-size=4096"
    if [ -f s2_usb3_ctl.c ]; then
        clang $AARCH64_FLAGS $RAW_STATS_FLAG -o s2_usb3_ctl s2_usb3_ctl.c usb_bulk.c
        echo "Built s2_usb3_ctl ($(stat -c%s s2_usb3_ctl) bytes)"
    fi
    if [ -f s2_sdr_daemon.c ]; then
        # ODJI_PROFILE=1 adds per-stage timing (cpu_busy/cpu_canvas/loop_ms/in_mbps)
        # to analog.status; it costs two clock_gettime calls per analog iteration.
        PROFILE_FLAG=""
        [ -n "${ODJI_PROFILE:-}" ] && PROFILE_FLAG="-DODJI_PROFILE"
        # Opt-in AArch64 experiments. Affinity is restricted to offline replay.
        case "${ODJI_CVBS_MODE:-scalar}" in
            scalar) ;;
            profile) PROFILE_FLAG+=" -DODJI_CVBS_PROFILE" ;;
            neon) PROFILE_FLAG+=" -DODJI_CVBS_NEON" ;;
            parallel|pinned)
                PROFILE_FLAG+=" -DODJI_CVBS_NEON -DODJI_CVBS_WORKER"
                if [[ $ODJI_CVBS_MODE == pinned ]]; then PROFILE_FLAG+=" -DODJI_CVBS_PIN"; fi ;;
            *) echo "Invalid ODJI_CVBS_MODE" >&2; exit 2 ;;
        esac
        # -mtune=cortex-a55 schedules for the E3T A55 while keeping the A53 ISA.
        clang --target=aarch64-linux-gnu -mcpu=cortex-a53 -mtune=cortex-a55 -O3 -Wall -Wextra $DCACHE_FLAG $PROFILE_FLAG $MATH_FLAG $LTO_FLAG $PGO_FLAG -fno-stack-protector -ffreestanding -fno-builtin -nostdlib -static $AARCH64_LD -Wl,--build-id=none -Wl,-z,noseparate-code -Wl,-z,max-page-size=4096 -o s2_sdr_daemon s2_sdr_daemon.c fm_cvbs_demod.c analog_routes.c rx_diversity.c
        echo "Built s2_sdr_daemon ($(stat -c%s s2_sdr_daemon) bytes)"
    fi
    if [ -f fm_cvbs_demod.c ]; then
        clang --target=aarch64-linux-gnu -mcpu=cortex-a53 -mtune=cortex-a55 -O3 -Wall -Wextra $MATH_FLAG $PGO_FLAG -ffreestanding -fno-builtin -c fm_cvbs_demod.c -o "$BUILD_TMP"/fm_cvbs_demod_aarch64.o
        echo "Verified aarch64 cross-compile of fm_cvbs_demod.c ($(stat -c%s "$BUILD_TMP"/fm_cvbs_demod_aarch64.o) bytes)"
        rm -f "$BUILD_TMP"/fm_cvbs_demod_aarch64.o
    fi
fi

if [ -f fm_cvbs_demod.c ] && [ -f test_fm_cvbs.c ] && command -v gcc >/dev/null 2>&1; then
    gcc -O3 $MATH_FLAG -Wall -Wextra -DODJI_FM_CVBS_TEST fm_cvbs_demod.c rx_diversity.c test_fm_cvbs.c -lm -o "$BUILD_TMP"/test_fm_cvbs_build
    "$BUILD_TMP"/test_fm_cvbs_build
    "$BUILD_TMP"/test_fm_cvbs_build --n3-sync
    "$BUILD_TMP"/test_fm_cvbs_build --transients
    "$BUILD_TMP"/test_fm_cvbs_build --diversity
    rm -f "$BUILD_TMP"/test_fm_cvbs_build
fi

if [ -f analog_routes.c ] && [ -f test_analog_routes.c ] && command -v gcc >/dev/null 2>&1; then
    gcc -O2 -Wall -Wextra analog_routes.c test_analog_routes.c -o "$BUILD_TMP"/test_analog_routes_build
    "$BUILD_TMP"/test_analog_routes_build
    rm -f "$BUILD_TMP"/test_analog_routes_build
fi

# Clipping-aware antenna diversity: detector, selection rules, hysteresis and
# the phase-continuity property the daemon relies on.
if [ -f rx_diversity.c ] && [ -f test_rx_diversity.c ] && command -v gcc >/dev/null 2>&1; then
    gcc -O2 -Wall -Wextra -I. rx_diversity.c test_rx_diversity.c -o "$BUILD_TMP"/test_rx_diversity_build
    "$BUILD_TMP"/test_rx_diversity_build
    rm -f "$BUILD_TMP"/test_rx_diversity_build
fi
# Ordered depth-N bulk-IN pipeline: out-of-order completions, short URBs, a
# failed URB, refill-before-consume and the sync fallback, all without hardware.
if [ -f usb_bulk.c ] && [ -f test_usb_bulk.c ] && command -v gcc >/dev/null 2>&1; then
    gcc -O2 -Wall -Wextra usb_bulk.c test_usb_bulk.c -o "$BUILD_TMP"/test_usb_bulk_build
    "$BUILD_TMP"/test_usb_bulk_build
    rm -f "$BUILD_TMP"/test_usb_bulk_build
fi

if [ -f video_state.h ] && [ -f test_video_state.c ] && command -v gcc >/dev/null 2>&1; then
    gcc -O2 -Wall -Wextra test_video_state.c -o "$BUILD_TMP"/test_video_state_build
    "$BUILD_TMP"/test_video_state_build
    rm -f "$BUILD_TMP"/test_video_state_build
fi

if [ -f search_hold_proto.h ] && [ -f test_search_hold.c ] && command -v gcc >/dev/null 2>&1; then
    gcc -O2 -Wall -Wextra test_search_hold.c -o "$BUILD_TMP"/test_search_hold_build
    "$BUILD_TMP"/test_search_hold_build
    rm -f "$BUILD_TMP"/test_search_hold_build
fi

if [ -f fm_s8_ap.h ] && [ -f test_fm_s8_ap.c ] && command -v gcc >/dev/null 2>&1; then
    gcc -O2 -Wall -Wextra test_fm_s8_ap.c -lm -o "$BUILD_TMP"/test_fm_s8_ap_build
    "$BUILD_TMP"/test_fm_s8_ap_build
    rm -f "$BUILD_TMP"/test_fm_s8_ap_build
fi

# M7 on-die FM front-end POC (poc-backlog.md 1.1): host test, then a
# Cortex-M7 cross-compile size check (both float ABIs) for the die budget.
if [ -f fm_fe_m7.c ] && [ -f test_fm_fe_m7.c ] && command -v gcc >/dev/null 2>&1; then
    gcc -O2 -Wall -Wextra fm_fe_m7.c test_fm_fe_m7.c -lm -o "$BUILD_TMP"/test_fm_fe_m7_build
    "$BUILD_TMP"/test_fm_fe_m7_build
    rm -f "$BUILD_TMP"/test_fm_fe_m7_build
fi
# V-sync detector + ring-window arithmetic shared with the AP hook.
if [ -f fm_sync_detect.c ] && [ -f test_fm_sync_detect.c ] && command -v gcc >/dev/null 2>&1; then
    gcc -O2 -Wall -Wextra fm_sync_detect.c test_fm_sync_detect.c -lm -o "$BUILD_TMP"/test_fm_sync_detect_build
    "$BUILD_TMP"/test_fm_sync_detect_build
    rm -f "$BUILD_TMP"/test_fm_sync_detect_build
fi

# Shared-memory canvas seqlock under real SMP concurrency (POC 1.6).
if [ -f canvas_shm.h ] && [ -f test_canvas_shm_race.c ] && command -v gcc >/dev/null 2>&1; then
    gcc -O2 -Wall -Wextra -I. test_canvas_shm_race.c -o "$BUILD_TMP"/test_canvas_race_build
    timeout 120 "$BUILD_TMP"/test_canvas_race_build
    rm -f "$BUILD_TMP"/test_canvas_race_build
fi

if [ -f fm_sync_detect.c ] && command -v arm-none-eabi-gcc >/dev/null 2>&1; then
    arm-none-eabi-gcc -mcpu=cortex-m7 -mthumb -Os -ffreestanding -fno-builtin -Wall -Wextra -c fm_sync_detect.c -o "$BUILD_TMP"/fm_sync_detect_m7.o
    if arm-none-eabi-nm -u "$BUILD_TMP"/fm_sync_detect_m7.o | grep -q .; then
        echo "ERROR: fm_sync_detect.c pulls in a libgcc helper (the hook is -nostdlib)" >&2
        arm-none-eabi-nm -u "$BUILD_TMP"/fm_sync_detect_m7.o
        exit 1
    fi
    echo "Verified Cortex-M7 cross-compile of fm_sync_detect.c (libgcc-free, $(stat -c%s "$BUILD_TMP"/fm_sync_detect_m7.o) B)"
    rm -f "$BUILD_TMP"/fm_sync_detect_m7.o
fi

if [ -f fm_fe_m7.c ] && command -v arm-none-eabi-gcc >/dev/null 2>&1; then
    arm-none-eabi-gcc -mcpu=cortex-m7 -mthumb -Os -ffreestanding -fno-builtin -Wall -Wextra -c fm_fe_m7.c -o "$BUILD_TMP"/fm_fe_m7_sf.o
    arm-none-eabi-gcc -mcpu=cortex-m7 -mthumb -mfloat-abi=hard -mfpu=fpv5-sp-d16 -Os -ffreestanding -fno-builtin -Wall -Wextra -c fm_fe_m7.c -o "$BUILD_TMP"/fm_fe_m7_hf.o
    arm-none-eabi-size "$BUILD_TMP"/fm_fe_m7_sf.o "$BUILD_TMP"/fm_fe_m7_hf.o | tail -3
    echo "Verified Cortex-M7 cross-compile of fm_fe_m7.c (soft+hard float)"
    rm -f "$BUILD_TMP"/fm_fe_m7_sf.o "$BUILD_TMP"/fm_fe_m7_hf.o
fi

# The diversity selector must stay libgcc-free for a later Cortex-M7 build.
if [ -f rx_diversity.c ] && command -v arm-none-eabi-gcc >/dev/null 2>&1; then
    arm-none-eabi-gcc -mcpu=cortex-m7 -mthumb -Os -ffreestanding -fno-builtin -Wall -Wextra -c rx_diversity.c -o "$BUILD_TMP"/rx_diversity_m7.o
    if arm-none-eabi-nm -u "$BUILD_TMP"/rx_diversity_m7.o | grep -q .; then
        echo "ERROR: rx_diversity.c pulls in a libgcc helper (the hook is -nostdlib)" >&2
        arm-none-eabi-nm -u "$BUILD_TMP"/rx_diversity_m7.o
        exit 1
    fi
    echo "Verified Cortex-M7 cross-compile of rx_diversity.c (libgcc-free, $(stat -c%s "$BUILD_TMP"/rx_diversity_m7.o) B)"
    rm -f "$BUILD_TMP"/rx_diversity_m7.o
fi

# Circular DMA snapshot: two-segment read must be bit-identical to rotating.
if [ -f iq_wrap.h ] && [ -f test_iq_wrap.c ] && command -v gcc >/dev/null 2>&1; then
    gcc -O3 -Wall -Wextra -I. test_iq_wrap.c -o "$BUILD_TMP"/test_iq_wrap_build
    "$BUILD_TMP"/test_iq_wrap_build
    rm -f "$BUILD_TMP"/test_iq_wrap_build
fi

# D-cache window for the AP hook: model test of the MPU/CCR/maintenance sequence.
# A simulation, not hardware evidence — see findings/sdr/m7-dcache.md.
if [ -f m7_cache.h ] && [ -f test_m7_cache.c ] && command -v gcc >/dev/null 2>&1; then
    gcc -O2 -Wall -Wextra -I. test_m7_cache.c -o "$BUILD_TMP"/test_m7_cache_build
    "$BUILD_TMP"/test_m7_cache_build
    rm -f "$BUILD_TMP"/test_m7_cache_build
fi

# Quiet-window bench probe: only the verdict logic runs here.  The device run that
# actually samples 0x73340000 while stock runs is a bench step, not a host test.
if [ -f quiet_window_probe.py ] && command -v python3 >/dev/null 2>&1; then
    python3 quiet_window_probe.py --selftest
fi

# fast_atan2f / fast_recip accuracy (the hardware divide was replaced).
if [ -f fm_cvbs_demod.c ] && [ -f test_fast_math.c ] && command -v gcc >/dev/null 2>&1; then
    gcc -O2 -Wall -Wextra -I. test_fast_math.c -lm -o "$BUILD_TMP"/test_fast_math_build
    "$BUILD_TMP"/test_fast_math_build
    rm -f "$BUILD_TMP"/test_fast_math_build
fi

if [ -f analog_offline.c ] && command -v gcc >/dev/null 2>&1; then
    gcc -O2 -Wall -Wextra analog_offline.c fm_cvbs_demod.c analog_routes.c -lm -o "$BUILD_TMP"/analog_offline_build
    gcc -O3 -Wall -Wextra -DODJI_FM_CVBS_TEST fm_cvbs_demod.c rx_diversity.c test_fm_cvbs.c -lm -o "$BUILD_TMP"/test_fm_cvbs_dump
    ODJI_DUMP_PHASE="$BUILD_TMP"/odji_phase.bin "$BUILD_TMP"/test_fm_cvbs_dump >/dev/null
    "$BUILD_TMP"/analog_offline_build ap8 "$BUILD_TMP"/odji_phase.bin "$BUILD_TMP"/odji_phase.ppm >/dev/null
    ODJI_DUMP_IQ16="$BUILD_TMP"/odji_iq16.bin "$BUILD_TMP"/test_fm_cvbs_dump >/dev/null
    "$BUILD_TMP"/analog_offline_build host16 "$BUILD_TMP"/odji_iq16.bin "$BUILD_TMP"/odji_iq16.ppm 15360000 0 >/dev/null
    if [ -s "$BUILD_TMP"/odji_phase.ppm ] && [ -s "$BUILD_TMP"/odji_iq16.ppm ]; then
        echo "analog_offline ap8/host16 smoke: OK ($(stat -c%s "$BUILD_TMP"/odji_phase.ppm) / $(stat -c%s "$BUILD_TMP"/odji_iq16.ppm) B PPM)"
    else
        echo "analog_offline smoke: FAIL" >&2
        exit 1
    fi
    rm -f "$BUILD_TMP"/test_fm_cvbs_dump "$BUILD_TMP"/odji_phase.bin "$BUILD_TMP"/odji_phase.ppm "$BUILD_TMP"/odji_iq16.bin "$BUILD_TMP"/odji_iq16.ppm
fi

if [ -f die-usb/build.sh ] && command -v clang >/dev/null 2>&1; then
    sh die-usb/build.sh
fi

# Goggles 2 (ZV900 / Pigeon) volatile SDR targets
if [ -f pigeon_rta7_hook.c ] && [ -f pigeon_rta7_hook.ld ] && command -v arm-none-eabi-gcc >/dev/null 2>&1; then
    arm-none-eabi-gcc -mcpu=cortex-a7 -marm -O2 -ffreestanding -nostdlib -T pigeon_rta7_hook.ld pigeon_rta7_hook.c -o "$BUILD_TMP"/pigeon_rta7_hook.elf
    arm-none-eabi-objcopy -O binary "$BUILD_TMP"/pigeon_rta7_hook.elf pigeon_rta7_hook.bin
    echo "Built pigeon_rta7_hook.bin ($(stat -c%s pigeon_rta7_hook.bin) bytes)"
fi
if [ -f pigeon_iq_tx.c ] && command -v arm-none-eabi-gcc >/dev/null 2>&1; then
    arm-none-eabi-gcc -mcpu=cortex-a7 -marm -O3 -ffreestanding -nostdlib -fno-builtin -static -Wl,--build-id=none -Wl,-e,_start -Wall -Wextra pigeon_iq_tx.c -o pigeon_iq_tx
    echo "Built pigeon_iq_tx ($(stat -c%s pigeon_iq_tx) bytes)"
fi
if command -v clang >/dev/null 2>&1; then
    AARCH64_LD_G2=""
    if ! command -v aarch64-linux-gnu-ld >/dev/null 2>&1 && command -v ld.lld >/dev/null 2>&1; then
        AARCH64_LD_G2="-fuse-ld=lld"
    fi
    G2_AARCH64_FLAGS="--target=aarch64-linux-gnu -mcpu=cortex-a53 -mtune=cortex-a55 -O3 -Wall -Wextra $MATH_FLAG -fno-stack-protector -ffreestanding -fno-builtin -nostdlib -static $AARCH64_LD_G2 -Wl,--build-id=none -Wl,-z,noseparate-code -Wl,-z,max-page-size=4096"
    if [ -f pigeon_adb.c ]; then
        clang $G2_AARCH64_FLAGS pigeon_adb.c -o pigeon_adb
        echo "Built pigeon_adb ($(stat -c%s pigeon_adb) bytes)"
    fi
    if [ -f pigeon_sdr_daemon.c ] && [ -f fm_cvbs_demod.c ]; then
        clang $G2_AARCH64_FLAGS -I. pigeon_sdr_daemon.c fm_cvbs_demod.c -o pigeon_sdr_daemon
        echo "Built pigeon_sdr_daemon ($(stat -c%s pigeon_sdr_daemon) bytes)"
    fi
fi
