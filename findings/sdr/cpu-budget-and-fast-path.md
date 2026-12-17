# CPU budget and the analog fast path

**Question this answers:** the analog FPV decode runs with all four Cortex-A55 cores
at 90–95 %, of which roughly 2.2 cores are ours. Where does that time actually go,
what did we already remove, and what is left to take?

**16 December update.** The original estimates below are host measurements
and static AArch64 analysis. [N3 on-device replay](n3-bench.md) measured
a median 2,022 ms profiled scalar and 916 ms pinned parallel processing
per 1,001 ms of synthetic NTSC. The paced run still missed 212 deadlines.
These measurements exclude RF intake, the display consumer and panel.

---

## 1. TL;DR — ranked actions

| # | Action | Expected saving | Risk | State |
|---|---|---|---|---|
| 0 | **Measure per stage and per process** (`ODJI_PROFILE`, `/proc/<pid>/stat`, `top -H`, `scaling_cur_freq`) | makes everything else rankable | none | **done** (`cpu_usb`/`cpu_demod`/`cpu_canvas`) |
| 1 | `run_iq_capture` (M7): return the *actual* filled length and abort after ~10–20 ms of no pointer progress; A55 processes only valid bytes | removes the 500 ms dead-window stall and the 1–2 MB/loop of stale demodulation | medium (volatile ITCM hook) | next |
| 2 | `ant_scan` → one `CMD_SCAN_CH` when all probed chains are ANT2/ANT3 (N3), capture loop for RX0/RX1 | replaces up to 4 captures/chain + 50 ms settle; N3 AUTO scan ~106 ms → ~2 ms | low | **done** (fallback kept) |
| 3 | Canvas: persistent fd + `pwrite` + seqlock instead of open/write/close/rename | 0.02–0.1 core at 25 Hz; removes f2fs inode churn/wear | low | **done** (atomic fallback kept) |
| 4 | Precompute the per-pixel chroma LO table instead of 2 transcendentals per pixel | ~35 % of `decode_scanline`, ~15–20 % of the phase demod | none | **done** |
| 5 | Hoist per-sample constants; decimate envelope tracking to 1/8; `always_inline` | ~18 float ops/sample + one call frame per sample | low | **done** |
| 6 | Skip FFT/waterfall/FM-scope while a field is locked | 16×256-pt FFT + 2048-sample discriminator per window | none | **done** |
| 7 | Canvas only on a new field, ≤33 Hz, in both video and spectrum mode | ~2/3 of the 921 KB/frame I/O | none | **done** |
| 8 | Two-segment circular-ring read (no 3×1.9 MB rotate) + fused DC/de-interleave | 4× less memory traffic; **3.9× on the 1.9 MB extract (host `-O3`)** | low | **done** |
| 9 | Display mod: faster 2× blit | **negative** — every variant measured slower at `-O2`; the 4-store loop already vectorises | — | rejected |
| 10 | `taskset` the daemon/compositor apart, modest `nice`; verify OPP/governor | latency/jitter, no raw CPU; throttling can cost 50 % | low | next |
| 10b | **Replace DJI's heavy functions** (DVR, O4 source, compositor/EW) with cheaper stubs — see §10 | potentially large, but must be measured per function | high | investigate |
| 11 | Precompute per-pixel sample indices/fractions (`px_idx/px_frac/px_ip/...`) in `decode_scanline` | **3.2× on decode** (1.0→0.30 ms/field on the host) | none | **done** |
| 11b | `frecpe` reciprocal instead of `fdiv` in `fast_atan2f` | removes the per-sample hardware divide on i16/host8 (A55 `fdiv` ≈ 10–15 cyc, `frecpe`+2 Newton ≈ 4–6) | low | **done** (PSNR unchanged, max phase err 0.00021 rad) |
| 11c | NEON the pixel loop | realistic 1.2–1.5× overall | medium | investigate |
| 12 | AP8 + M7 decimation to 7.68 MSPS (`bw=3` currently rejected) | 2× throughput, ~half A55 baseband; the only path to realtime NTSC | medium-high (M7) | investigate |
| 13 | M7 sync-metadata at **3.84 MSPS only** (full rate is 5–8× over its read ceiling) | removes host sync search, not scanline work | high | investigate (narrow) |
| 14 | Stop/renice DJI processes | unlikely to be the bottleneck; stop = USB/UI/radio breakage | high | **do not stop**; measure first |
| 15 | S2 DSP core | none realistically | — | **unverified** (no demonstrated execution path) |

The changes that matter for the current PR #15/AP8 path are **#4**, **#7** and the
canvas/`run_iq_capture` work, because that path already skips the discriminator and
the FFT.

## 2. What the pipeline actually does per iteration

`host16` (and `host16raw`) per 16 ms capture window:

1. `CMD_IQ_CAPTURE` / `CMD_IQ_STREAM_RAW` → 1.9 MB into `g_iq_buf` (USB).
2. ~~`unroll_iq_buf()` → up to 3 full passes over 1.9 MB when the DMA ring wrapped.~~
   Replaced by a two-segment read (`sdr/iq_wrap.h`): the snapshot is consumed as
   `raw+off..end` then `raw..off`, so there is no rotate. `unroll_iq_buf()` remains
   only for the phase-aligned COMBINE path, which needs a linear buffer.
3. `process_iq_frame()`:
   - DC mean over the whole window (one pass),
   - de-interleave + DC removal into `g_demod_iq` (second pass),
   - `fm_cvbs_process_i16()` (discriminator + baseband),
   - 16×256-pt FFT + waterfall,
   - 2048-sample FM discriminator for the scope/sync score.
4. `render_canvas()` → `fm_cvbs_blit_640x360` (230 K px) + HUD + **921,664 B file write**
   (open/write/close/rename).
5. `write_analog_status()` every 4th tick → `read_soc_temp_c()` (sysfs open/read/close)
   + another atomic file write.

`ap8` (the route PR #15 uses) per window:

1. `CMD_IQ_DEMOD_S8` → 15.36 MB/s of one-byte phase samples (M7 already did the
   discriminator).
2. RMS over 8 K samples + `fm_cvbs_process_phase_i8()` over the whole window.
3. Scope fill (512 samples).
4. `render_canvas()` → blit + 921 KB write.

So on `ap8` the A55 cost is **baseband + scanline decode + canvas I/O**, and nothing else.
That is exactly where the work below went.

---

## 3. Measured stage split (host, x86 reference)

`fm_cvbs_demod` only, 15.36 MSPS, NTSC, 3 fields per run, min of 5 runs:

| Path | before | after | speed-up |
|---|---:|---:|---:|
| `process_i16` (discriminator + baseband + decode), color | 5.83 ms/field | ~3.65 ms/field | 1.60× |
| `process_phase_i8` (**AP8**), color | 4.24 ms/field | ~2.25 ms/field | 1.88× |
| `process_i8` (host8), luma | 2.35 ms/field | ~1.55 ms/field | 1.52× |
| `process_i16` at 7.68 MSPS, luma | 2.49 ms/field | ~1.65 ms/field | 1.51× |

Stage isolation (host, `sdr/bench.sh`, best of 5):

| Stage | before | after |
|---|---:|---:|
| `decode_scanline` (240 lines × 640 px) | ~1.0 ms/field (6.5 ns/px) | **~0.30 ms/field (2.0 ns/px)** |
| baseband per-sample (phase input) | ~1.8 ms/field (7.1 ns/sample) | **~1.35 ms/field (5.3 ns/sample)** |
| i16 discriminator (on top of baseband) | ~1.3 ms/field | **~1.2 ms/field** |
| `fm_cvbs_blit_640x360` | ~0.015 ms/frame | ~0.015 ms/frame |

The decode stage is now **3.2× faster**: the per-pixel grid (sample index, fraction,
and the two ±½-subcarrier comb taps) is precomputed in `fm_cvbs_apply_std()`, so the
inner loop has no float→int conversions and no position multiply. A short line still
takes the clamped scalar path.

PSNR is unchanged in every test (25.01 / 22.13 / 23.80 / 24.95 dB), and the PAL,
interlace, gap and dropout tests all pass.

**Why the i16 path is usually the wrong default:** the discriminator alone costs about
as much as the entire baseband + decode. `ap8` moves it to the M7 and cuts the USB
payload (1 byte/sample instead of 2–8). It is not free on the M7 — the per-sample
uncached read + integer divide caps `DEMOD_S8` around 4 MSPS — but at the rates that
actually fit over USB it is the better split.

---

## 4. What was changed, and why it is safe

### 4.1 Chroma LO table (`fm_cvbs_apply_std`)
The output pixel grid is `fpos = act_start + x·step`, fixed for a given sample rate
and standard. The old loop evaluated `fast_cosf(w_sc·fpos)` and `fast_sinf(w_sc·fpos)`
**for every pixel** (≈9.2 M px/s). Both are now a 640-entry table built once per
standard/rate change. The burst rotation (`ref_u`, `ref_v`) is still per line because
the burst phase varies.

*Caveat:* when a pathological short line triggers the `sc_margin` clamp, `fpos` no
longer equals the nominal grid position, so the table phase is off for the clamped
edge pixels. Those lines are already torn; the effect is cosmetic.

### 4.2 Hoisted constants
`min_hsync_s`, `resync_run_s`, `vsync_s`, `line_limit` and the whole line geometry
(back porch, sync tip, burst window, `act_start`, `step`, `sc_half_f`) were recomputed
from `sample_rate_hz` on **every sample / every line**. They now live in the struct and
are refreshed by `fm_cvbs_apply_std()` on init and on an NTSC↔PAL flip.

### 4.3 Decimated envelope tracking
`sync_level`, `white_level`, `span` and the slice threshold track AGC/fading, which
move on a ~10 ms scale. Updating them every 8th sample is still >100× faster than the
signal and removes ~12 float ops from 7 of every 8 samples. The threshold is held in
`sync_thr_cur` between refreshes.

### 4.4 `always_inline`
The freestanding AArch64 build emitted an out-of-line call with a 12-register
prologue/epilogue for every one of 15.36 M samples/s. Inlining removes it (the phase
loop is now a single 501-instruction function with no per-sample `bl`).

### 4.5 Daemon: skip dead work while locked
While `cvbs_ok` is set the canvas shows only the picture, so the FFT, the waterfall and
the FM-scope discriminator are not drawn. They are skipped. The spectrum fallback still
runs whenever video is *not* locked.

### 4.6 Rejected: "luma-only" fast path
Skipping the `±½`-subcarrier comb in the colour-killed case looked like an easy ~25 %
decode win, but the comb is also the reconstruction low-pass: removing it costs
**3.7 dB PSNR** (23.80 → 20.14 dB) and makes the picture visibly softer. Keep it.

### 4.7 Daemon: canvas cadence
`sdr-view` polls `sdr-canvas.bin` every **50 ms** and only re-blits when the header
`seq` changes. The daemon was rewriting 921 KB on every capture window. It now writes
only when a new field completed **and** at most every 40 ms (25 Hz). That is a ~2–3×
reduction in canvas I/O with no visible change.

---

### 4.8 Correctness fixes found by the adversarial review
- **Staging ring too small for N3.** `CVBS_STAGE_LINES` was 128 (≈8.1 ms), but one
  16 ms N3 window is ~251 lines. Any window whose first V-sync arrived late overflowed
  and `place_staged()` discarded the whole batch → half-field tearing on N3. Raised to
  352 (a full PAL field + margin), and `fm_cvbs_reset_line()` now drops the previous
  window's staged tail because the daemon sleeps between captures, so it is not
  adjacent to the new window's V-sync.
- **`force_std` was dead.** Setting it after init disabled auto-detect but left
  `detected_std`, `nom_line_samples`, geometry and the LO table on NTSC. It now drives
  all of them.
- **LO table vs clamped lines.** On a short/noisy line the sample position is clamped
  but the table holds the nominal phase; those edge pixels now recompute the phase.
- **Canvas cadence.** The 40 ms cap sat just above the G3 ~38 ms capture cadence and
  halved the update rate; it is now 30 ms.

### 4.9 Canvas: persistent fd + seqlock
`write_file_atomic()` created a new inode every frame (open + write + close + rename),
which is f2fs metadata churn and write amplification on top of the 921 KB copy. The
daemon now keeps one fd, `ftruncate`s once, and publishes with three `pwrite`s:
header (seq odd) → pixels → header (seq even). The reader checks the seq before and
after the read and retries on a torn frame; a `reserved[0] == 1` protocol marker keeps
old atomic-rename files readable. Any short write closes the fd and falls back to the
old atomic path, and the fallback header is left even/valid. Host test:
`mods/mods/sdr-view/test_host.sh` covers the good path, the odd-seq reject and the
legacy path.

### 4.10 Profiling split: USB vs demod vs canvas
`ODJI_PROFILE=1` now reports `cpu_usb`, `cpu_demod` (route time minus USB: unroll +
DC + demod + FFT) and `cpu_canvas`, plus `loop_ms` and `in_mbps`. `s2_cmd()` is wrapped
with a timer only in profile builds; non-profile builds are unchanged (`#define
s2_cmd s2_cmd_impl`).

### 4.11 Reproducible stage benchmark
`sdr/bench.sh` builds `sdr/bench_demod.c` and prints the per-stage split (decode,
baseband/AP8, i16/host16, blit) as best-of-5. Current host reference:

```
decode_scanline : ~0.30 ms / 240-line field
baseband (ap8)  : ~1.35 ms / field
i16 (host16)    : ~2.55 ms / field
blit 640x360    : ~0.015 ms / frame
```

Use it to check that a change moved the intended stage; use `ODJI_PROFILE` for the
real A55 split.

### 4.12 Precomputed per-pixel sample grid
`decode_scanline` used to recompute, for every output pixel, `fpos = act_start + x·step`
plus three `float→int` conversions and the two ±½-subcarrier tap positions. All of that
is fixed per standard/rate, so `fm_cvbs_apply_std()` now stores `px_idx`, `px_frac`,
`px_ip`, `px_fpf`, `px_in`, `px_fnf` (640 entries each) and a `px_min_len` guard. A full
line uses the table; a short/noisy line (`line_len < px_min_len`) takes the old clamped
scalar path, including recomputing the chroma phase. Decode dropped from ~1.0 to
**~0.30 ms/field on the host (3.2×)**, with every PSNR unchanged.

### 4.13 Two-segment circular DMA read (no rotate)
The RX dump engine writes into a fixed SHARERAM ring, so a capture can start anywhere
in it. The old code rotated the whole 1.9 MB buffer (tail→tmp, head→tmp, tmp→ring) to
linearise it. `sdr/iq_wrap.h` now splits the snapshot into two contiguous, time-ordered
segments (`raw+off..end`, then `raw..off`) and the DC measure, de-interleave and demod
iterate them directly. `unroll_iq_buf()` remains only for the phase-aligned COMBINE
path, which needs a linear buffer.

The extraction is bit-identical to the rotate (host test over six wrap offsets, all
samples and words) and removes three full copies: ~4× less memory traffic. On the
1.9 MB window the host extract is **3.9× faster at `-O3`** (`0.088 → 0.023 ms`);
on the A55 the win is larger because 1.9 MB + 1.9 MB of temp far exceeds its L2.

### 4.14 `ant_scan` fast path (N3)
AUTO antenna selection used up to four `CMD_IQ_CAPTURE` retries per chain plus a
`CMD_SET_BW` + 50 ms settle. When every probed chain is ANT2 (0x04) or ANT3 (0x08) —
the N3 case — one `CMD_SCAN_CH` capture measures **both** chains (the M7 computes the
RMS), so the scan is one ~2 ms command instead of ~106 ms. G3's RX0/RX1 masks are not
covered by that command and fall through to the existing loop. `rsp.status` is checked,
so a failed tune falls back rather than selecting on noise. The classification is
`odji_ant_scan_is_23()` in `analog_routes.c`, covered by `test_analog_routes.c`.

### 4.15 `frecpe` reciprocal in `fast_atan2f`
The per-sample FM discriminator divided `mn/mx` in hardware. AArch64 now seeds a
reciprocal with the single `FRECPE` instruction plus two Newton steps; other targets
use a bit-hack seed. Host accuracy check (`test_fast_math.c`): `fast_atan2f` max error
**0.00021 rad** (documented bound 0.004), `fast_recip` max relative error **6.6e-6**.
Every PSNR is unchanged. The host i16 bench is slightly slower because x86 uses the
bit-hack path; the daemon runs the `frecpe` path, where A55's iterative `fdiv`
(≈10–15 cycles) is replaced by ≈4–6.

---

## 5. Where the CPU actually goes (corrected)

The earlier draft of this section assumed the analog loop ran at 60 fields/s and
multiplied per-field costs by 60. That is impossible: `host16` needs 1.9 MB per window
over a measured 25.5 MB/s USB link, so the loop is capture-bound. The repo's only live
number is **0.34 of one core** for the daemon at ~2 fields/s. At that rate the demod is
~0.01–0.05 core, not 0.5, and the daemon (single-threaded) can never be 2.2 cores.

| Consumer | Realistic cost | Why the old estimate was wrong |
|---|---:|---|
| baseband + decode (`ap8`) | 0.01–0.05 core at 2 fields/s; 0.2–0.5 only at the ~26 window/s USB ceiling | per-field cost × 60 fields/s |
| USB read + kernel copies | mostly *blocked* wall time, ~2–8 ms CPU per 983 KB | assumed 61 MB/s nominal |
| canvas write (after #6) | ~0.02–0.1 core at 25 Hz; ~0.2 at 60 Hz | 60 Hz × 921 KB |
| display mod: 921 KB read + 2× blit, **per discovered surface** | 0.1–0.6 core if several surfaces | assumed one surface |
| `unroll_iq_buf` (`host16`) | **removed** for single-lane/div; ~1–2 ms/loop only for COMBINE | two-segment read avoids 3 copies |
| `run_iq_capture` dead-window stall | **the biggest single waste**: up to 500 ms/loop and 1–2 MB of stale data demodulated | not modelled |
| `ant_scan` (AUTO default) | N3: one `CMD_SCAN_CH` (~2 ms) instead of ~106 ms; G3 still captures RX0/RX1 | fast path added |
| DJI O4 / compositor / f2fs writeback | remainder of the 2.2-core observation | needs per-process measurement |

Two consequences:

1. **The 2.2-core figure must be decomposed per process/thread** (`/proc/<pid>/stat`,
   `top -H`, `/proc/stat`, `scaling_cur_freq`). The daemon is single-threaded; the
   display mod, the compositor and DJI's own threads are the likely majority. Do not
   optimize the demod to chase a number it does not own.
2. **Both capture routes are far from realtime at 15.36 MSPS.** `CMD_IQ_DEMOD_S8`
   (AP8) does a per-sample *uncached* 32-bit read plus an integer divide on the M7, so
   it caps around 4 MSPS; `host16` caps at 25.5 MB/s / 8 B ≈ 3.2 MSPS. Realtime needs
   either 7.68 MSPS with M7 decimation (`bw=3`, which `CMD_SET_BW` currently rejects)
   or a non-USB transport. AP8 still wins on streaming and USB volume, but it is not
   a free discriminator.

## 6. Measuring it on the device

Build with profiling:

```sh
ODJI_PROFILE=1 ./sdr/build.sh      # adds -DODJI_PROFILE
# deploy s2_sdr_daemon, enter analog mode, then read:
cat /data/local/tmp/odji/analog.status
```

New keys (only when built with `ODJI_PROFILE`):

| Key | Meaning |
|---|---|
| `cpu_busy` | % of wall time spent in USB command + demod |
| `cpu_canvas` | % of wall time spent in canvas render + status + antenna |
| `loop_ms` | average analog loop period |
| `in_mbps` | input bytes/s through the demod (15.4 for `ap8`, ~61 for `host16`) |

If `cpu_busy` is small but `loop_ms` is large, the bottleneck is the capture/sleep
side, not the decoder. If `cpu_canvas` is large, attack the display path. Compare
`ap8` vs `host16` on the same signal to price the discriminator.

The existing `34 %` in `FINDINGS_LOG.md` is *total* daemon CPU at ~2 fields/s before
these changes; it does not say which stage. These keys add that split. For per-process
ground truth, sample `/proc/<pid>/stat` utime+stime over 10 s in analog and again in
digital, and read `/sys/.../scaling_cur_freq` so a low OPP does not masquerade as a
code regression.

---

## 7. Hardware offload — what is real

- **S2 AP (Cortex-M7):** already computes the FM discriminator and emits phase bytes
  (`CMD_IQ_DEMOD_S8`, `cmd=15`). The bandwidth math rules out the obvious version of
  the idea:
  - single-lane 16-bit I/Q is 8 B/sample → **122.9 MB/s at 15.36 MSPS**, **61.4 MB/s
    at 7.68 MSPS**, **15.4 MB/s at 3.84 MSPS**;
  - the CPU-touched streaming path is measured at **6.0–8.2 MB/s** (`CMD_IQ_STREAM_I8`,
    `findings/sdr/rxdfe-and-iq-streaming.md:82`); only the zero-copy DMA path reaches
    25.5 MB/s, and that path does not let the CPU touch the samples.

  So **full-rate sync/video on the M7 is not feasible** (5–8× over the read ceiling),
  and the full CVBS demod is impossible anyway: its state is ~1.03 MiB while the hook
  has 256 KiB of RAM. The only defensible prototype is **3.84 MSPS single-lane
  (`bw=0..2`): a fixed-point 450 kHz LPF + H/V detector emitting line-boundary
  timestamps**, added inside `run_iq_demod_s8()` so it reuses samples already in
  registers. Output is tiny (~15.7 k H-sync/s). It removes host sync search and gap
  staging, **not** the host scanline/chroma work. At 3.84 MSPS the baseband is only
  1.9 MHz, so it is a sync/metadata path, not full-quality video.
  Risk: the AP also owns pairing, power control and GFSK glue; AP8 already leaves the
  hook endpoint unresponsive after repeated runs. **Prototype with a watchdog.**
- **M7 decimation of the phase stream:** a wash as a bandwidth trick (phase is already
  the minimum 1 B/sample), and at full rate the M7 cannot read the samples anyway.
  Useful only as part of dropping the hardware rate.
- **S2 DSP:** The [CEVA-X reference](../dsp/README.md) covers the ISA and offline
  tools. OpenDJI has yet to demonstrate custom demodulation on this core. No DSP
  throughput is included in this budget.
- **S2 L1C / CP:** fixed-function PHY/MAC controllers, no general-purpose DSP path.
- **A55 NEON:** present, but A55 float32 throughput is ~2 lanes/cycle, not 4. The
  1-pole IIR is a serial recurrence and cannot be vectorised across samples. The pixel
  loop has gather loads (`line_buf[idx]`) that defeat clean vectorisation. Realistic
  gain is ~1.2–1.4×, not 4×. **Low priority** after the scalar wins above.

---

## 8. DJI's own processes

Do **not** stop or freeze `dji_sys`, `dji_glasses` or `dji_sdrs_agent`. The repo has
documented failure modes for each:

| Action | Failure |
|---|---|
| stop `dji_sys` | USB gadget (`2ca3:0020`) tears down; physical power-cycle to recover |
| stop `dji_glasses` | stock UI dies; the overlay lives inside it; loader health watchdog can disable mods |
| stop `dji_sdrs_agent` | die resets to BootROM `2ca3:0040`; full re-bringup |

In analog mode the radio is retuned away from the O4 link, so the O4 decoder has no
input and is likely already idle — measure before assuming it is the 2.2 cores. A
modest `renice`/cgroup weight on `dji_glasses` (not `SIGSTOP`) is the only low-risk
experiment, and it must be watched with display-frame/health monitoring. The display
mod's own 2× CPU blit is the safest place to cut: it is our code, and it runs at 20 Hz
inside `dji_glasses`.

Note also: the daemon is **single-threaded** (no pthread/clone in `s2_sdr_daemon.c`),
so it can consume at most one core. Any "2.2 cores are ours" figure must therefore
include the display mod and/or other threads — the attribution needs measuring, not
assuming.

---

## 9. Open questions

1. What is the on-device `cpu_busy` vs `cpu_canvas` split on `ap8`? (§6)
2. Which process/thread actually owns the "2.2 cores" — `s2_sdr_daemon` cannot exceed
   one core. Measure with `top -H` / `/proc/<pid>/stat`.
3. Is the 90–95 % load partly thermal/DVFS? Read `scaling_cur_freq` before trusting
   any per-field timing; a 1.8→1.2 GHz drop inflates every number by 50 %.
4. How much of the loop is the 500 ms `run_iq_capture` dead window, and can the M7
   return the real filled length?
5. ~~Is the display mod's 20 Hz poll the actual live-view rate...~~ **Answered from
   source (2026-12-10):** `mod_sdr_view` polls at **60 Hz** (`usleep(16000)`), blits
   **only when the canvas seqlock sequence changes**, into **every** discovered
   1920×1080 surface (not just the newest), with the 2×-centered CPU blit; the daemon's
   canvas floor is **16 ms (62.5 Hz)** — no artificial 20/33 Hz ceiling remains. The
   live-view rate therefore equals the demod field rate today (the ~500 ms cycle
   dominates). The real remaining cost is the **921 KB file round-trip per published
   field**: trivial at today's ~2 fields/s, but it becomes the next ceiling (~55 MB/s
   of file I/O at 60 fields/s) the moment the receive cycle is fixed — replace it with
   a dmabuf hand-off before celebrating realtime (poc-backlog §1.6). Whether the
   compositor can scale a 640×360 buffer in hardware stays open.
6. ~~Does `unroll_iq_buf` fire on every `host16` window, and is the 3-pass rotate worth
   replacing?~~ Done: the two-segment path removes it for single-lane/div. Only COMBINE
   still rotates; measure whether that path matters.
7. Can the M7 afford the sync LPF at 3.84 MSPS, or is its task budget already full?
8. What does `dji_glasses` actually burn in analog mode with the O4 pipeline idle?

---

## 10. Can we stub or replace DJI's implementation?

Short answer: **yes at function granularity — that is already how the mods work — and
no at process granularity.** `dji_glasses` is ~1,197 functions plus `libew_gls.so`
(31,798 functions) and owns display init, the ION/dmabuf surfaces, the compositor, the
input path, the OSD and the DVR. Reimplementing it is a project, not a stub. But
replacing individual heavy functions with cheaper ones is exactly what the loader
already enables.

### 10.1 Mechanisms already in the tree

| Mechanism | Where | What it can replace |
|---|---|---|
| `LD_PRELOAD` + `dlsym(RTLD_NEXT)` | `display-hook`, `buzzer-mute`, `background`, `compositor-hook` | any exported symbol: `duss_hal_display_push_frame`, `buzzer_play`, `open/openat`, `compositor_init` |
| 16-byte AArch64 branch inline hook | `input-guard` (`EwBspKeyEventProcess` / `EwBspTouchEventProcess`) | non-exported EW functions, with a trampoline |
| GOT / vtable patch | `menu-inject` (`libew_gls.so` object-vtable slots) | EW menu objects and callbacks |
| Compositor postprocess callback | `compositor-hook` → `compositor_register_postprocess_callback` | per-frame work after composition |
| `/proc/self/maps` dmabuf scan | `overlay-panel`, `sdr-view`, `analog-menu` | direct pixel writes into the 1920×1080 ARGB surfaces |
| Release-fork + OMX tunnel | `pc-display` (`extra_blending`, URL `0x0100000D`) | the whole video plane: drive it directly, no stock pipeline |

So "replace their implementation" is a spectrum, not a binary.

### 10.2 Candidates, in order of evidence

| Target | What it costs | Cheaper replacement | Verdict |
|---|---|---|---|
| **DVR recorder** | Records the screen at ~30 fps (per the Discord report; the encoder path is not decompiled in this repo). The SoC exposes `HevcEnc/H264Enc` hardware codecs, so it may be cheap — **measure** | Default DVR off in analog (`analog-menu` already has `dvr_source`/`dvr_quality`/`record-toggle`), or record our canvas directly instead of re-capturing the composited screen | **try first** — lowest risk, user-visible toggle already exists |
| **O4 decoder source** (`wl_prot_vdec` → `libOmxWlVdecSource`) | In analog the radio is retuned away from O4, so it probably has no input and is already idle | Interpose its submit/empty-buffer path to return "no frame" | **measure first**; likely zero saving |
| **Compositor / EW** (`liblw_compositor`, `libewrte_gfx_soft`) | Recomposites 1920×1080 every ~20 ms; EW is a **software** renderer (no GPU), so a static UI may still repaint | (a) postprocess callback to skip redundant frames; (b) make our canvas a full-screen opaque plane so only one layer is blended; (c) the `pc-display` takeover below | **investigate** — highest potential, highest risk |
| **Display blit** (`sdr-view`) | 1280×720×4 per surface at 20 Hz | Measured: the existing 4-store loop is already the fastest variant (row-expand, 64-bit pair, memcpy all slower at `-O2`) | **no change** |
| **Screensaver / background** | Stock animation can repaint continuously | `background` already intercepts `open/openat`; freeze the screensaver while analog is active | low value unless measured |
| **Buzzer** | tiny | already muted by `buzzer-mute` | done |

### 10.3 The endgame: a minimal display owner

`pc-display` already proves the only genuinely large win: fork, close the inherited
display fds, release the stock UI parent, open
`OMX.dji.iv_renderer.yuv.extra_blending` and push frames directly. A "low-CPU analog
mode" could reuse that path to drive the plane with our 640×360 canvas and **bypass the
EW software renderer and the multi-layer compositor entirely** for the duration of
analog FPV.

What that buys: no EW repaint, no 1080p blend, no stock O4 layers. What it costs: the
stock OSD/menus/DVR are gone while it runs; recovery is a `dji_glasses` restart; and
the loader health watchdog disables mods after 5 unclean boots in 120 s. It is a
mode, not a permanent replacement, and it must be fw-versioned.

### 10.4 What not to do

- Do **not** stop/freeze `dji_sys`, `dji_glasses` or `dji_sdrs_agent` (USB gadget
  teardown / dead UI / radio re-enumeration to BootROM).
- Do **not** assume the O4 pipeline is the 2.2 cores until `top -H` shows it. The
  radio is retuned in analog; an idle decoder saves nothing.
- Do **not** replace `dji_glasses` wholesale.

### 10.5 Order of work

1. Measure per thread inside `dji_glasses` (`top -H`, `perf`, the `display-hook`
   push counter, `overlay-health render=live/static`) with O4 linked vs analog.
2. If the DVR is hot: default it off in analog (menu toggle, no RE).
3. If the compositor is hot: register a postprocess callback to drop redundant
   frames (already in `compositor-hook`), then try a single full-screen plane.
4. Only then consider the `pc-display`-style takeover.

---

## 11. The consolidated low-CPU analog mode

Everything above collapses into one configuration. Nothing here is speculative
except the items marked *investigate*.

**Producer (`s2_sdr_daemon`)**
- Route **AP8** (`CMD_IQ_DEMOD_S8`): the M7 does the discriminator, USB drops to
  1 B/sample, no 500 ms full-capture stall. Use `host16` only as a fallback.
- Sample rate: **15.36 MSPS for PAL colour**, **7.68 MSPS for NTSC luma** if
  `CMD_SET_BW bw=3` is accepted (currently rejected — *investigate*).
- Demod: LO table + per-pixel grid + hoisted constants + 1/8 envelope tracking +
  `always_inline` + `frecpe` reciprocal (1.6–1.9× end-to-end on the host).
- Skip FFT/waterfall/FM-scope while a field is locked.
- Canvas: persistent fd + `pwrite` + seqlock, 33 Hz ceiling, only on a new field.
- Capture: two-segment ring read (no rotate); `ant_scan` uses one `CMD_SCAN_CH` on N3.
- Build with `ODJI_PROFILE=1` while tuning; ship without it.

**Consumer (`mod_sdr_view`)**
- Seqlock-aware reader (done), 20 Hz poll, existing 4-store blit (measured fastest).
- Optional *investigate*: blit only the newest surface if the compositor uses one.

**DJI side**
- Do not stop any DJI process.
- Default DVR off in analog (menu toggle, no RE) — *try first*.
- If `top -H` shows the compositor/EW hot: postprocess callback, then a single
  full-screen plane, then the `pc-display`-style takeover (*investigate*).

**Measurement checklist (do this before any further tuning)**
1. `ODJI_PROFILE=1`, read `analog.status`: `cpu_usb` vs `cpu_demod` vs `cpu_canvas`,
   `loop_ms`, `in_mbps`.
2. `top -H -p $(pidof dji_glasses)` and `/proc/<pid>/stat` for the daemon; identify
   the threads that own the "2.2 cores".
3. `cat /sys/class/thermal/thermal_zone0/temp` and the CPU `scaling_cur_freq` — a low
   OPP inflates every per-field number by up to 50 %.
4. Compare `ap8` vs `host16` on the same signal; compare DVR on vs off.
5. Only then pick the next item from §1.
