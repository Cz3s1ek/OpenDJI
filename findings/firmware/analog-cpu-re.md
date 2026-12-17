# Analog CPU: static RE of the stock E3T system (fw 0900)

**Scope:** static reverse engineering of the N3 `V01.00.0900` system image and the
decompiled `system/bin` / `system/lib64` set, aimed at one question: **where can CPU be
reclaimed for analog FPV without hardware in the loop?** Everything here is read from
`~/Projekt/opendji-archive/artifacts/zv300-0900/` (rootfs + `decomp/` +
`decomp-rest/`). Hardware confirmation is deferred to the checklist in §8.

> All binaries and configs below are target data. Values are quoted, not executed.

---

## 1. The stock system already pins the hot processes

`system/bin/product_config.sh` (`product_debug_late_config`) runs at boot:

```sh
taskset -ap 6 `pgrep dji_media_serve`   # CPUs 1+2
taskset -ap 8 `pgrep dji_glasses`       # CPU 3
```

So the four A55 cores are already partitioned:

| Core | Owner |
|---|---|
| CPU 3 | `dji_glasses` — EW UI render + the `sdr-view`/`analog-menu` overlay blits |
| CPU 1+2 | `dji_media_server` — O4 decode, DVR, liveview/stream graph |
| CPU 0 | everything else (`dji_sys`, `dji_sdrs_agent`, `dji_wlm`, `dji_agent`, `dji_amt`, `dji_ftpd`, `dji_fcdump`, `dji_charger`, `dji_arhome`, `dji_gfsk_agent`, `dji_sec`, `dji_lte`) plus **our unpinned `s2_sdr_daemon`** |

**Consequence:** the daemon currently competes with the misc services on CPU 0 while the
display mod owns CPU 3. Pinning the daemon to a core the media server is *not* using is
the cheapest possible scheduling win, and it needs no code change.

`sys_perf_monitor` is also put in its own cgroup at **10 % of one core**
(`cpu.cfs_quota_us=10000`, `cpu.cfs_period_us=100000`).

---

## 2. `sys_perf_monitor` is started unconditionally

`system/bin/dji_e3t_platform_config.sh` (`platform_service_late_config`) contains a bare:

```sh
start sys_perf_log
```

`init.e3t.rc` defines `service sys_perf_log /system/bin/sys_perf_monitor` (marked
`disabled`, but the script above starts it). `/etc/sys_perf_common.conf` has:

```
enable       = 1
period_ms    = 500
log_path     = /blackbox/system/sys_perf
max_loading  = 10
```

So a 500 ms CPU/DDR sampler writes to `/blackbox` for the whole session, capped at 10 %
of one core. That is **~0.1 core plus flash writeback that we never use**. Disabling it
(`enable = 0`, or `setprop ctl.stop sys_perf_log`) is a free win; verify the process is
running first (`pidof sys_perf_monitor`).

`trace_mmc.sh` is started in the same function (`trace_mmc.sh &`) and killed in
`product_debug_late_config` (`kill -9 \`pgrep trace_mmc.sh\``). It reads the eMMC/SD
`mrq_trace` in a `while true; sleep 2` loop, so **confirm it is actually gone** on
device (`pidof trace_mmc.sh`); a surviving `cat` child would keep reading trace nodes.

---

## 3. The EW UI renderer and the compositor are event-driven

This kills the "software renderer repaints 1080p at 60 fps" hypothesis.

- `libew_gls.so` `ew_gui_thread` (`external/ew/platform/ew_framework.c`) processes
  input, timers and signals, then checks `CoreRoot__DoesNeedUpdate`. Only if it returns
  true and `EwBspHasAvailableBufferForRender()` is true does it run
  `EwBeginUpdate → CoreRoot_UpdateGE20 → EwEndUpdate` (the software render). Otherwise
  it sleeps (`usleep(2000)`, or a 10 ms pause loop) and logs
  `EW-PLATFORM: PROF: GUI Update Time %lu ms` only when it *does* render.
- `liblw_compositor.so` `CompositorPrivThread` loops on
  `CompositorPriv::needUpdate()`. `needUpdate()` walks every `CompositorClientPriv` and
  returns true only if a client has a frame queued (`getFrameQueSize > 0`) or a pending
  command (`peepFrontCmd`). Otherwise it waits on
  `duss_osal_event_wait(..., 20000, ...)` — the 20 ms is the **timeout**, not a
  recompose cadence.

So a static UI (menu closed, analog canvas written straight into the dmabuf) should
render/compose almost nothing. If the device shows otherwise, something is invalidating
continuously; the EW log line `GUI Update Time` and the `ew_rendering` FPS counter
(`prof_cacl_fps(0xe,"ew_rendering")`) are the evidence to look for.

Our overlay does not enter that path at all: `sdr-view` writes the dmabuf and calls
`odji_display_hook_repush()`, which interposes `duss_hal_display_push_frame` — the
direct display-plane push (the same call `test_disp` uses to drive a plane from a timer).
It is not a compositor client submission, so a 20 Hz overlay push does not trigger a
1080p recomposite.

---

## 4. The DVR is a hardware OMX graph

`/etc/recorder_cfg.json`:

```json
"NormalRecord":       { "IsEnable": true,  "HasOmxGraph": true },
"BackgroundRecord":   { "IsEnable": true,  "HasOmxGraph": false, "ShareOmxGraphWith": "NormalRecord" },
"RecordStreamSink":   { "IsEnable": true,  "HasOmxGraph": false, "ShareOmxGraphWith": "NormalRecord" },
"RecSrc":  { "Name": "video_reader.mdc", "MdcChannelList": [
              { "ChlName": "zv900_liveview_lcdc_chn" }, { "ChlName": "zv900_liveview_pigeon_chn" } ] }
```

and the encoder components registered in the image are:

```
OMX.dji.video_encoder.avc.vc8000e
OMX.dji.video_encoder.hevc.vc8000e
```

The recorder therefore takes the **LCDC/liveview writeback** as its source and encodes
on the **Hantro `vc8000e` hardware encoder** — not a CPU encoder. Turning the DVR off
will not recover a core; it removes graph plumbing and buffer copies only. The
interesting part is that `RecordStreamSink` and `BackgroundRecord` are enabled and share
the `NormalRecord` graph, so the media graph exists even when the user is not recording
to a file.

---

## 5. `dji_media_server` can be stopped on purpose

`dji_media_server.rc` is property-driven:

```
on property:dji.media_server=1   start dji_media_server
on property:dji.media_server=0   stop  dji_media_server
```

The stock `wlm_cfg.json` **test** block does exactly `stop dji_media_server` /
`start dji_media_server` around a liveview test, and `dji_sys` itself sets
`property_set("dji.media_server", ...)` in the AG80X low-power entry path
(`sys_platform_v1_ag801.c`). Both prove it is a supported, recoverable operation. In analog mode the O4 link is gone, so the media server's
decode/stream graph has no useful input. Stopping it frees **CPU 1+2** (the cores it is
pinned to), which can then host the daemon. This is the single largest scheduling lever
found in the RE and is testable with one property.

Caveat: confirm nothing in the analog display path lives in `dji_media_server`. The EW
UI, the compositor and the dmabuf overlay are in `dji_glasses`; the media server is the
O4/DVR/liveview pipeline.

**Interaction with the clip-poll fix (§7).** Stopping the service removes the clip
polling too, and removes the whole graph; the clip-poll cache removes only the
polling and leaves the graph alive. Prefer the cache when O4 may come back in the
same session (it is what the stock aircraft switch expects), and keep this property
as the big hammer for a pure-analog session. Do not combine the two in one
measurement: they overlap, and `dji_media_server 0` already takes the clip cost to
zero.

---

## 6. The ACPU is probably 1.2 GHz, not 1.8 GHz

`system/bin/dji_cpu_pll_frequency_check.sh` hard-codes the expected ACPU PLL per product:

| Product | ACPU PLL |
|---|---:|
| `e3t_udp`, `e3t_ac103` | **1200 MHz** |
| `eagle2_*` | 1600 MHz |
| `full_e1e_wm232` | 2150 MHz |
| other `full_e1e_*` | 1600 MHz |

The goggles report `ro.product.name=e3t_zv300` (`/system/build.prop`), which is not in
the table, so the check is skipped — but the **E3T family value is 1200 MHz**. If the
real `acpu_pll` is 1.2 GHz, every cycle estimate in
[`../sdr/cpu-budget-and-fast-path.md`](../sdr/cpu-budget-and-fast-path.md) should be
scaled by 1.5×, and the historical "160 ms CPU/field" is far less implausible.
**Verify on device before trusting any per-field timing.**

---

## 7. The background-clip polling loop: 5–7 % of all four cores

The "all four cores at 90–95 %" observation is not the compositor and not the DVR.
One concrete, measured consumer is a **1 Hz question that re-decodes every stored
clip**, and it is the one item on the old candidate list that is now fully located
in our own image.

**The loop.** In O4 the goggles keep the last seconds of video in the background.
While that recorder is idle, `RecordManager::bgRecTask` in `dji_glasses` asks the
media service for the last background clip, `sleep(1)`, and asks again. The service
caches nothing: for that one query it opens **every** `.mov` in
`/mnt/media_rw/emulated` and runs `avformat_find_stream_info` on each just to read
its length. In analog the background recorder never starts, so the loop runs for
the whole flight, at the UI's priority.

**Where it is in the 0900 image** (all from the archive; addresses are vaddrs):

| Image | Function | What it shows |
|---|---|---|
| `libapp_util.so` | `RecordManager::bgRecTask` @ `0x19c2f0` | `sleep(1)` @ `0x19c520`; when `getRecordStateByID(rm,1)==1` it calls `media_recorder_get_param(rm->handle, &param)` @ `0x19c558`; `param[0..7]` = `{0x10, 1}` loaded from `.rodata 0x1241d0`; handle = `RecordManager+0x18`, created once by `createRecordClient` |
| `libapp_util.so` | `RecordManager::init` @ `0x19be20` | the only other `get_param` calls: mask `0x1` id `0` (normal record state) and mask `0x1` id `1` (background record state) — both must keep passing |
| `libMediaRecorderServer.so` | `MediaBackgroundRecorderObj::getParameter` @ `0x2da00` | mask bit 4 (`0x10`) → `getPlayBackUrl()`; the reply is `__strcpy_chk(param+0x54, url, 0x100)` |
| `libMediaRecorderServer.so` | `MediaBackgroundRecorderObj::getPlayBackUrl` @ `0x2d200` | `opendir("/mnt/media_rw/emulated")`, skip directories, keep `*.mov` without `.trinf`, `access()` to drop incomplete files, sort, then per file `getVideoFileDuriation()` |
| `libMediaRecorderServer.so` | `getVideoFileDuriation` @ `0x2cd60` | `avformat_open_input` → `avformat_find_stream_info` → `avformat_close_input`, duration from `AVFormatContext+0x440` |

So the cost is **linear in the number of `.mov` files** in that directory: each
question runs one full ffmpeg stream-info probe per clip, every second. That is the
"clip count affects the gain" rule — eight clips is the upstream bench case; an
empty or single-clip card hides the whole effect.

**External bench result (G3 01.00.1600).** Tinkerglass PR #139
identified the same loop and interposed `media_recorder_get_param` to answer the
`0x10`/recorder-1 query from the first reply while analog is on. Their bench, eight
clips stored, analog on, no transmitter, three 20 s runs: `dji_media_server`
**9.2–9.4 % → 2.6–2.7 % of all four cores**, idle **15.0–15.8 % → 22.1–24.0 %**.
Those figures are theirs and must not be quoted as ours until §8 is run on the N3.

**Our port.** `mods/mods/clip-poll/` does the same interposition in the odji-mods
framework: only mask `0x10` / recorder `1` is answered from cache, everything else
forwards; the cache is dropped after a 10 s pause in the asking, on another
recorder handle, on a failed call, outside analog, **and after 10 s of age** (our
addition — with only the pause rule, 1 Hz polling refreshes the timer forever and a
new O4 background clip would never be seen). Because it only replaces an answer,
it touches no file and no graph state. One property makes a kept answer tolerable
at all: `bgRecTask` only asks while the background recorder is idle (state `1`); a
recording takes the state-`3` branch and asks nothing, so a stale answer can only
span the gap between recordings, never a recording.

**Measured on the N3 (2026-12-12).** Ten clips (`0.mov`–`9.mov`) on the card, the
stock UI restarted with `mod_clip_poll` preloaded from `/vendor`, and `analog.conf`
toggled between `mode=0` (pass-through) and `mode=1` (cached). The counter is
`/proc/884/stat` fields 14+15, sampled 24–26 s apart from the `dji_services` domain
(the adb `su` domain cannot read `/proc`):

| Condition | Δ ticks | Window | CPU of one core |
|---|---:|---:|---:|
| `mode=0`, query passes through | 1,491 | 24 s | **62 %** |
| `mode=1`, answer cached | 513 | 26 s | **20 %** |

So the query costs ~42 percentage points of one core (~10.5 % of all four), and the
cache removes about 68 % of the media server's total. `clip-poll.state` during the
cached run read `hits=32 fetches=5 passes=3`: one real query per ~8 s (the 10 s age
cap) and ~1 hit/s, with `passes` still growing. The residual ~20 % is the
liveview/stream graph plus those capped queries.

Method notes: BusyBox `top` on this build has no `-H`, so per-thread sampling is not
available and the process total is what was used. `bgRecTask` runs in `dji_glasses`,
not in the media server; the cost lands on the server's `dji_media_serve`/binder
threads, so a per-thread attribution needs a different tool. `/proc` is only
readable from the `dji_services` domain, reached here through the stock `sys_perf`
hook; the manual UI must be started in that same domain and `dji.glasses_service`
restored to `1` afterwards. The loader's crash guard writes `DISABLED` after
repeated kills — remove it before a bench launch and let the UI live 30 s so the
boot is marked clean.

**Remaining candidates** from the old §7 list, still unmeasured: the liveview/stream
graph with no consumer, `dji_wlm`/`dji_sdrs_agent` polling, `sys_perf_monitor`
(§2) + `trace_mmc.sh` if it survived, our own daemon and overlay, and the low CPU
OPP (§6). §8 is the measurement plan that separates them.

---

## 8. Hardware checklist (tonight)

Run in analog mode with a live VTX, one step at a time, and record before/after:

```sh
# 0. clock + governor (settles the 1.2 vs 1.8 GHz question)
cat /sys/kernel/debug/clk/acpu_pll/clk_rate
cat /sys/devices/system/cpu/cpu*/cpufreq/scaling_cur_freq
cat /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor
cat /sys/devices/system/cpu/cpu*/cpufreq/scaling_max_freq

# 1. per-core and per-thread load
mpstat -P ALL 1 5
top -H -b -n 1 -p $(pidof dji_glasses)
top -H -b -n 1 -p $(pidof dji_media_server)
top -H -b -n 1 -p $(pidof s2_sdr_daemon)

# 2. what is actually running
pidof sys_perf_monitor trace_mmc.sh
ps -A -o pid,comm,args | grep -E "dji_|sys_perf|trace_mmc"

# 3. reclaim the sampler, measure
setprop ctl.stop sys_perf_log        # or enable=0 in /etc/sys_perf_common.conf
# compare daemon cpu_busy / loop_ms / frames

# 4. stop the media pipeline in analog, measure
setprop dji.media_server 0
# compare; restore with: setprop dji.media_server 1
# (this also removes the clip polling of §7; see the A/B in §8.1 for the
#  narrower fix that keeps the graph alive)

# 5. pin the daemon to a core the media server is not using
taskset -p 4 $(pidof s2_sdr_daemon)  # CPU 2 (or 2/4 = CPU1, after step 4)
# compare cpu_busy / loop_ms / frames

# 6. EW/compositor actually idle?
logcat -d | grep -E "GUI Update Time|ew_rendering|COMPOSITOR-PRIV"
```

Expected, in order of confidence: **step 4** frees two pinned cores; **step 5** removes
cross-core contention; **step 3** recovers ~0.1 core + flash writes. None require a
code change; all are reversible. If step 4 breaks the analog canvas, restore
`dji.media_server 1` and stop there.

### 8.1 The clip-poll A/B (read-only, no TX)

Purpose: confirm on the N3 that the `0x10` query is what burns the media server's
CPU, and that the cache removes it. Analog on, **no transmitter**, nothing else
changed between the two runs.

**Done 2026-12-12; result in §7 (62 % → 20 % of one core).** The recipe below is kept
as the reproducible version, with two corrections found on the unit: BusyBox `top`
has no `-H`, and `/proc` is readable only from `dji_services` (the adb `su` domain
sees no DJI process at all). Sample `/proc/<pid>/stat` fields 14+15 from the
`sys_perf`-hook domain instead of `top`.

```sh
# 0. one-time, read-only: how many clips does the loop probe? (linear cost)
adb shell 'ls -l /mnt/media_rw/emulated | grep -c "\.mov$"'   # may be denied: see note

# 1. before, with the stock media service (no mod)
adb shell 'pidof dji_media_server'
for i in 1 2 3; do
  adb shell 'top -H -b -n 1 -p $(pidof dji_media_server)' | tail -n +7
  sleep 20
done

# 2. after: same session, clip-poll mod in LD_PRELOAD, UI restarted
adb shell 'cat /data/local/tmp/odji/clip-poll.state'   # hits= fetches= passes=
for i in 1 2 3; do
  adb shell 'top -H -b -n 1 -p $(pidof dji_media_server)' | tail -n +7
  sleep 20
done
```

`bgRecTask` lives in `dji_glasses` (the client), not in the media server, so there is
no `bg_rec_task` line in the server's thread list; compare the **process total**
(`/proc/<pid>/stat` 14+15) instead. Expect it to drop by the upstream amount only
if the card holds several clips: the cost is one `avformat_find_stream_info` per
`.mov` per second, so eight clips is the upstream case and a nearly empty card will
show almost nothing. `clip-poll.state` is the cross-check: `fetches=` should grow by
about one every 10 s (our freshness cap), `hits=` by about one per second, and
`passes=` must keep growing — if `passes=` stops, the mod is swallowing queries it
should not.

On the shared unit `/mnt/media_rw/emulated` is not readable from the adb context
(`ls` returns "Permission denied" even as root). Count the clips from the Album UI
instead, or read the media server's own log line `[MediaRecorderServer] File list:
%s` (tag `DUSS85`) if it is visible.

Note: the stock service keeps the graph alive, so this A/B is the safe one for a
session that may switch back to O4. `setprop dji.media_server 0` (step 4) is the
bigger hammer and must not be combined with it in the same measurement.


---

## 9. Follow-ups for REA (binary-level, when useful)

- `liblw_compositor.so` `CompositorPriv::doComposing` — count the per-frame work and
  confirm the postprocess callback can drop a frame before the LCDC push.
- `libOmxC2dCompositor.so` / `libOmxEagleC2d.so` / `/dev/c2d` — the 2D accelerator API
  for a hardware 640×360 → 1280×720 scale instead of the mod's CPU blit. The EW addon
  `libc2d_eng.so` (`C2dEngine::doScale` / `doComposing`, opened on `/dev/dji_c2d`) is
  the in-process implementation to target.
- `libwl_codec.so` / `libduml_vcodec.so` `wl_venc_async_send_task` — how much of the
  media graph runs when no client consumes the stream. (`bgRecTask` itself is
  resolved: see §7 and `mods/mods/clip-poll/`.)
- `dji_sdrs_agent` radio-proxy loop — its polling rate and whether it can be throttled
  while the AP hook owns `usb0bulk10`.

---

## 10. The 507 ms receive cycle — located after this pass

The external report is now backed by a concrete code site. The cycle is a
frame-counted state machine in the L1C2 slot scheduler (`0x73029b22`, slot table
`0x2004c388`), with `cmp #50` at `0x7302a2c2` (50 × 10.13 ms = 506.5 ms) and
`cmp #10` at `0x7302a2bc` (101.3 ms). Full addresses, the `slot-watch` probe and
the one-word patch candidates are in
[`../sdr/analog-receive-cycle.md`](../sdr/analog-receive-cycle.md) §5.

The earlier raw scan for `0x40E5` (507 ms at 32.768 kHz) in `l1c_bllk.bin` was a
red herring: those bytes are inside a table of IEEE-754 doubles, not timers.

---

## 11. M7 offload: P1/P2/P4

P0 is implemented (truthful capture length + no-progress abort, `CMD_SCAN_CH`
using it, watchdog `bw=4`). The remaining ranked items:

- **P1 — streaming header desync.** `run_iq_demod_s8` sends the 16-byte header
  before the DMA-start wait. If the pointer never enters the ring, the host waits
  the full 4 s timeout and reopens USB (~250 ms), so a stalled AP8/RAW/I8 window
  costs ~4.75 s. Fix: send the header after the start, set `hdr.len = 0` if the
  pointer never entered the ring, and for a mid-stream stall pad the remainder
  with phase 0 plus a status bit (~60 ms instead of 4 s).
- **P2 — M7 ring read is the ceiling.** `run_iq_demod_s8`'s inner loop is ~50
  Thumb-2 instructions per sample with exactly one uncached 32-bit ring read
  (`ldr.w r1, [sl, r3]` at `0x51f34`, 8-byte stride) plus one `udiv`; the measured
  cap is ~4 MSPS. Replacing the per-sample read with an 8-byte `LDRD`, dropping
  `volatile` from the sample loads and keeping one `dsb` per chunk should roughly
  double the ceiling (~8 MSPS). That is the prerequisite for `bw=3` and
  phase-decimation to reach full rate.
- **P4 — per-line H/V metadata at 3.84 MSPS.** Feasible (15.7k H-sync/s × 4 B =
  63 kB/s, 8 KiB ring, ~3–5 % CPU) but low value: 3.84 MSPS cannot decode video
  (±1.92 MHz vs 4.2 MHz luma). Use a separate `CMD_IQ_SYNC` command returning
  `{head, tail, n, laps, idx[n]}`; never interleave timestamps into the phase
  stream (`0x00` is a legal phase code).

---

## 12. c2d / 2D engine — the wrong tool for the 2× blit

`libc2d_eng.so` exposes `EwAddons::C2dEngine::doScale` (6-arg
`(src, dst, x, y, w, h)`), and `openEngine()` opens `/dev/dji_c2d`. Under it,
`libduml_hal.so` provides `duss_hal_2d_device_open` / `create_instance` / `draw`
with draw ioctl `0xc2904302` and a 656-byte kernel command.

Constraints: both src and dst must be `duss_frame_buffer`s with a `duss_hal_mem`
handle at `+0x20` (format `+0x28`, w/h `+0x38/+0x3c`, stride `+0x40`); the
1920×1080 dmabufs `sdr-view` maps have no mem handle, so they cannot be a c2d
destination without allocating our own buffer (`dfb_alloc_buffer`).
`c2d_software_draw` only implements blend mode.

Conclusion: c2d is for **multi-layer blend into one buffer** (what `ComposerC2D`
does), not for a 2× upscale — the VOP plane already has a scaler. The real display
win is the plane 6 (GRAPH1) takeover documented in
[`../sdr/analog-intake-chroma-snr.md`](../sdr/analog-intake-chroma-snr.md) §10.
