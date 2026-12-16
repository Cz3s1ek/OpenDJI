# Analog intake, SNR sweep and progressive chroma

**Integration note, 16 December.** Sections 17–18 record experiments on
the contributor's G3 branch. The integrated [N3 decoder](n3-bench.md)
uses 16 KiB slices, explicit AP8 restarts and one shared-memory publish
site. Only HOST16 snapshots use the time-based gap estimate, bounded to
250 ms. The current luma reference spans several lines. Cache experiments
are disabled by default and G3 1400 remains excluded.

**Original scope:** the host-side analog intake contract, the first published
SNR-degradation curve for the FM-CVBS decoder, and the progressive chroma stage
that replaces the old all-or-nothing colour gate. All numbers are host-measured
with the synthetic FM-IQ generator in `sdr/test_fm_cvbs.c`; no hardware is needed
to reproduce them.

---

## 1. Intake contract

The demodulator is **stateful across samples**. A caller must tell it where the
signal is discontinuous, and may feed arbitrary-length chunks.

| Item | Contract |
|---|---|
| Window (one-shot capture) | `analog_iq_bytes()` = `0x1e0000` (N3, 16 ms @ 15.36 MSPS) or `0x000f0000` (G3, 8 ms). Windows are separated by a daemon sleep, so they are **not** contiguous. |
| Gap | The `host16` route estimates the inter-window gap from the wall-clock interval between two consecutive captures minus the previous window's own length, passes it via `fm_cvbs_set_gap()`, and feeds with `fm_cvbs_push_i16()` (no-skip intake, §17.1). `fm_cvbs_gap()` keeps `cur_line`/`field_parity` when the demod is locked (`seq_valid`, a V-sync seen, row placed); before lock, after a tune/antenna/standard/route change, or when the estimate is non-positive it falls back to `fm_cvbs_reset_line()`. Lines decoded before the first V-sync are staged and placed backwards from that V-sync; an overflow is discarded, never guessed. |
| Continuous intake | `fm_cvbs_push_i16/i8/phase_i8(d, data, n, seq)` accepts arbitrary `n`. `seq` must increase by one for contiguous data; any other value, or `seq_valid == 0`, calls `fm_cvbs_reset_line()`. A pending `fm_cvbs_set_gap(n > 0)` counts as a discontinuity on its own. The streaming routes (`ap8`, `host8`) use this; the one-shot `host16` uses the gap-estimated no-skip path (§17.1). |
| Sample counters | `hsync_count`, `vsync_count`, `frames_completed`, `lines_last_field`, `field_len_hint`. The daemon's `frames` counts **published canvases**, not decoded fields. |
| Telemetry | `est_snr_db` is the smoothed burst-power / back-porch-noise ratio (a control signal, **not** the RF SNR). `chroma_stage` is 0 full, 1 half (2-line), 2 quarter (4-line), 3 mono. |

The push API is the "variable bit intake" boundary: a front-end (USB capture,
file replay, phase bytes) only has to say whether the next chunk continues the
previous one. The demod no longer invents a window policy per route.

---

## 2. `est_snr_db` (real, not a placeholder)

`est_snr_db` was declared but never computed. It is now derived in the burst
block from the same quantities the colour gate already measures:

```
snr_lin = amp2 * cn / (4 * noise_p)
est_snr_db = 10*log10(snr_lin)          (smoothed 0.9/0.1 per line)
```

`amp2` is the burst power, `noise_p` the residual noise power in the burst
window, `cn` the burst sample count. `fast_log10f` (exponent + atanh series) keeps
it libm-free. The estimate is **compressed relative to the RF SNR**:

| synthetic SNR | `est_snr_db` |
|---:|---:|
| 30 dB | 25.0 |
| 20 dB | 21.5 |
| 10 dB | 14.2 |
| 0 dB | 0.8 |

It is monotonic and stable, which is what the chroma stage needs; it is not a
calibrated RF SNR.

---

## 3. Published SNR sweep

`ODJI_SWEEP_CSV=<path>` runs NTSC 15.36 MSPS at 30..0 dB in 1 dB steps (no
fading, zero LO offset) and writes one row per point. The CSV is
[`fm-cvbs-snr-sweep.csv`](fm-cvbs-snr-sweep.csv).

| SNR | luma PSNR | chroma MAE | colour | stage |
|---:|---:|---:|---|---:|
| 30 | 25.08 | 0.139 | locked | 0 |
| 25 | 24.86 | 0.140 | locked | 0 |
| 20 | 24.64 | 0.144 | locked | 0 |
| 18 | 24.53 | 0.138 | locked | 1 |
| 15 | 24.40 | 0.145 | locked | 1 |
| 12 | 23.61 | 0.145 | locked | 2 |
| 10 | 23.23 | 0.144 | locked | 2 |
| 8  | 21.80 | 0.155 | locked | 2 |
| 7  | 20.79 | 0.479 | mono   | 3 |
| 5  | 14.41 | 0.479 | mono   | 3 |
| 2  | 7.60  | 0.485 | mono   | 3 |
| 1  | 5.45  | 0.480 | unlocked | 3 |

Reading: **luma holds to ~7 dB** (the knee is 8→7 dB: 21.8→20.8), **colour
degrades smoothly from 18 dB and goes mono at 7 dB**, and **H-sync collapses at
~5 dB** (776 → 483). The old binary gate held "colour locked" down to 2 dB,
i.e. it kept painting noisy colour long after luma had fallen apart.

The sweep is the first open degradation curve for this decoder: it answers
"where does colour let go, where does luma hold" with a reproducible file.

---

## 4. Progressive chroma

The old gate was binary: burst power vs measured noise, `CK_SNR_K=3.0`,
hysteresis 0.35, 4-line hold — colour on or off.

The new stage is driven by `est_snr_db` with 2 dB hysteresis (improving a stage
needs +2 dB):

| Stage | `est_snr_db` | Chroma |
|---|---:|---|
| 0 | ≥ 20 | full (per-line LPF) |
| 1 | 15..20 | 2-line vertical average |
| 2 | 10..15 | 4-line vertical average |
| 3 | < 10 | mono |

The vertical history is a 4-slot ring (`u_hist[4][640]`, `v_hist[4][640]`), so
there is no per-line shift. The high-SNR path (`stage 0`) skips the history
stores entirely.

**Measured effect** (same sweep, chroma MAE lower is better):

| SNR | binary gate | progressive | delta |
|---:|---:|---:|---:|
| 12 dB | 0.169 | 0.145 | −0.024 |
| 10 dB | 0.174 | 0.144 | −0.030 |
| 9 dB  | 0.179 | 0.143 | −0.036 |
| 8 dB  | 0.198 | 0.155 | −0.043 |
| 7 dB  | 0.208 | mono  | colour dropped |

The weak-burst host test also improved: TEST7 chroma MAE 0.207 → 0.203 and luma
PSNR 24.77 → 24.86 dB.

---

## 5. Reproduce

```sh
cd sdr
gcc -O3 -DODJI_FM_CVBS_TEST fm_cvbs_demod.c test_fm_cvbs.c -lm -o /tmp/t
ODJI_SWEEP_CSV=/tmp/sweep.csv /tmp/t
# PAL test image:
ODJI_DUMP_PAL_CVBS=/tmp/pal_cvbs.bin ODJI_DUMP_PAL_IQ16=/tmp/pal_iq16.bin /tmp/t
```

`ODJI_FAST_MATH=1 ./build.sh` builds the daemon and the host suite with
`-ffast-math` (PSNR unchanged in the suite); the default keeps strict IEEE
semantics.


---

## 6. AP8 phase decimation (NTSC)

`set-decim 1` (`--decim 1`) makes the M7 keep every second phase byte in
`CMD_IQ_DEMOD_S8` (bit 24 of `a3`). The discriminator still reads and updates on
**every** input sample; only the output is decimated, so the phase stays
continuous and the flywheel is unaffected.

| | decim 0 | decim 1 |
|---|---:|---:|
| Phase output | 15.36 MB/s | **7.68 MB/s** |
| Requested output | 1.5 MB | **768 KB** |
| Input read (M7) | 1.5 MB | 1.5 MB |
| Host rate | 15.36 MSPS | **7.68 MSPS** |
| Host baseband | ~1.35 ms/field | **~0.7 ms/field** |

**NTSC only.** At 7.68 MSPS the band is ±3.84 MHz: luma loses its top 0.36 MHz
(slight softening), the 3.58 MHz chroma carrier is in band with a truncated upper
sideband. PAL chroma at 4.43 MHz aliases, so keep `decim 0` for PAL.

Live check (AP8 route): `set-decim 1`, then `analog.status` should show
`decim=1`, `in_mbps≈7.7`, and `cpu_demod` roughly halved while the NTSC picture
holds. `set-decim 0` restores 15.36 MSPS. The M7 hook is volatile; a bad image
resets the radio to stock (re-bringup ~45 s).


---

## 7. bw=3 (7.68 MSPS) — magic-gated DFE bandwidth

`CMD_SET_BW` (cmd 10) intentionally accepts only `{4,5}`: `set_bw_code()` rewrites
the stock O4 scan slots, and feeding `3` into stock code that has only seen 4/5/6
caused a Sparrow2 USB timeout on G3 (recovery is a full bring-up, ~45 s). The
guard stays.

`CMD_SET_BW_EX` (cmd 16) adds `bw=3` behind a magic word (`a1 = 0x0D1B0003`) and
does the safe order in one call:

```
stop the dump engine (L1C_RXDFE_DUMP_CTL+0x00 = 0, release +0x38)
set_bw_code(3)
```

The daemon applies it **after** the tune (`CMD_TUNE_5G` already waits 35 ms for
the RFIC PLL/AGC), and restores `bw=4` on `ant-scan`, `ant-survey`,
`RESTORE_DIGITAL`, mode exit and the stall watchdog.

| | bw=4 | bw=3 |
|---|---:|---:|
| DFE rate | 15.36 MSPS | **7.68 MSPS** |
| AP8 phase output | 15.36 MB/s | **7.68 MB/s** |
| Host baseband | ~1.35 ms/field | **~0.7 ms/field** |
| Band | ±7.68 MHz | **±3.84 MHz** |

**NTSC:** luma loses its top 0.36 MHz (slight softening); the 3.58 MHz chroma
carrier is in band with a truncated upper sideband. **PAL:** chroma at 4.43 MHz
plus sidebands is outside ±3.84 MHz — keep `bw=4` for PAL colour.

The M7 still caps around 4 MSPS on the uncached ring read, so `bw=3` halves the
laps but does not remove them; the LDRD read fix (ranked path, memo §P2) is the
prerequisite for full-rate benefit.

Live check: `set-bw 3`, then `analog.status` should show `bw=3`, `in_mbps≈7.7`,
`cpu_demod` roughly halved, and the NTSC picture holding. `set-bw 4` restores
15.36 MSPS and PAL colour.


---

## 8. decode_scanline split (ranked #4)

`decode_scanline` now has three explicit paths:

- **luma/comb, fast** (precomputed `px_*` grid): no chroma IIR and no vertical
  history, so the per-pixel work is independent;
- **luma/comb, scalar** (short/noisy line, clamped positions);
- **chroma** (serial `u_filt`/`v_filt` IIR + the progressive 4-slot ring).

The split removes the per-pixel `use_chroma` branch and isolates the serial
chroma recurrence. The luma loop is independent, but clang's cost model still
declines to vectorise it (`-Rpass`: *"the cost-model indicates that
vectorization is not beneficial"*): the sample positions are **gather loads**
(`lb[px_idx[x]]`, ~1.25 samples per pixel) and Cortex-A55 has no SVE gather.
A real SIMD win needs a restructure (process the active window at the sample
rate, then downsample), not just the loop split.

Host bench (`sdr/bench.sh`, shared/noisy host): decode (colour) ~0.39–0.44
ms/field, decode (luma) ~0.35–0.43 ms/field. The luma path is now branch-free
and separate; the measured delta is small on x86 and the structural benefit is
the isolation of the serial chroma stage.


---

## 9. LTO and PGO (ranked #5)

`build.sh` now has two optional knobs:

- **`ODJI_LTO=1`** — `-flto -fuse-ld=lld -Wl,-u,c_main`. The demod is inlined
  into the daemon; the binary grows **199,576 → 238,544 B**. The `-u c_main` is
  required because the naked `_start` references `c_main` from asm, which LTO
  would otherwise internalize. Needs device measurement before shipping.
- **`ODJI_PGO=<profdata>`** — a host-generated profile (`-fprofile-instr-generate`
  on the host suite, `llvm-profdata merge`) applies to `fm_cvbs_demod.c`; clang
  warns *"no profile data"* for the daemon/`analog_routes` TUs (expected). The
  daemon is **203,496 B**. Needs device measurement; the host profile's branch
  weights may not match the device workload.

The default remains strict IEEE, no LTO, no PGO.

---

## 10. Display plane 6 takeover (ranked #3, hardware-gated)

The display memo found the compositor is event-driven and the 20 Hz repush is a
direct plane latch; the CPU is the 2-surface blit (~442 MB/s of stores, 7–12 %
of CPU3). The real fix is to push the 640×360 canvas to **plane 6 (GRAPH1)** and
let the VOP scale/blend:

- `duss_hal_display_aquire_plane(disp, 6, &plane)`
- `plane_scale_set` (ioctl `0xc4204476`, `{enable, vsfirst, type, hsize=1280, vsize=720}`)
- `plane_crop_set` (ioctl `0xc4204472`, x=320 y=180 w=1280 h=720)
- `push_frame`

Validate with the stock `test_disp` first (zero code):

```sh
test_disp setorder ...
test_disp scale 6 1 0 0 1280 720
test_disp planecrop 6 1 320 180 1280 720
test_disp pushframe /data/local/tmp/odji/canvas.raw 6 13 640 360
```

Caveat: the 1920×1080 dmabufs `sdr-view` maps have no `duss_hal_mem` handle, so
the plane path needs `dfb_alloc_buffer` + `aquire_plane`, not the current blit
buffers. Not implemented until the `test_disp` validation runs on hardware.


---

## 11. On-device G3 measurement (2026-12-10)

G3 `e3t_zv902` fw `01.00.1400`, Sparrow2 brought up with the new hook, **AP8**
route, PAL VTX on Band A ch 1 (`5865 MHz`, `-70 dBm`, `hsync=100`, `cvbs=1`).
The daemon was built with `ODJI_PROFILE=1`; the percentages are of the analog
loop period.

| Config | `loop_ms` | `in_mbps` | `cpu_usb` | `cpu_demod` | `cvbs` |
|---|---:|---:|---:|---:|---:|
| `bw=4`, `decim=0` (baseline) | 545 | 2.8 | 74 % | 24 % | 1 |
| `bw=4`, `decim=1` | 529 | 2.6 | 75 % | 23 % | 1 |
| `bw=3`, `decim=0` | 655 | 1.1 | 84 % | 12 % | **0** |

**The loop is USB/M7-bound, not A55-bound.** `cpu_usb` is 74–84 % and
`cpu_demod` 12–24 %; `in_mbps` is 1.1–2.9 MB/s, far below the 15.36 MB/s the DFE
produces. The M7's per-sample uncached 32-bit ring read (memo P2) is the
ceiling. `decim` and `bw=3` therefore do not raise the frame rate on this unit;
they only reduce the A55 share.

- `decim=1` keeps the PAL luma locked (`cvbs=1`) and halves the A55 baseband
  work per output byte, but the loop stays ~530 ms because the M7 still reads
  every sample.
- `bw=3` halves `cpu_demod` (24 → 12 %) but **loses PAL lock** (`cvbs=0`) on
  this PAL VTX: at 7.68 MSPS the 4.43 MHz PAL chroma aliases and the stream is
  too gappy for the flywheel. It is an NTSC-luma mode only; an NTSC VTX is
  needed to confirm the luma path.
- `est_snr_db` reads 0–5 on this `-70 dBm` signal, so the progressive chroma
  sits at mono. The estimate is compressed at low SNR and needs a calibration
  point per standard before it drives the stage thresholds.
- **Robustness:** after `bw=3` → `bw=4`, the AP8 stream wedged (`in_mbps=0`,
  `cvbs=0`, `loop_ms=1050`) and the daemon's watchdog did not recover it; a
  fresh `s2_ap_bringup.py` did. The `bw=3` exit path needs the same
  stop-dump/retune/restore sequence as the entry, or the daemon should re-issue
  `CMD_IQ_DEMOD_S8` after a short timeout.

---

## 12. PAL live on G3: timing path verified, but the source is not a VTX (2026-12-10)

Follow-up to §11. The G3 was left running the PAL path (`set-standard pal`,
AP8, `bw=4`, `decim=0`) on 5865 MHz and the canvas was pulled and analysed
offline.

| Probe | Result |
|---|---|
| `standard` / `detected` | `pal` / `pal` |
| `hsync` / `cvbs` | 100 / 1 |
| `snr_db` / `signal_db` | 0 / −71 dBm |
| canvas | `0x5244534f`, 640×360, `seq` advancing 5354 → 5384 in ~9 s (~3.6 fields/s) |
| OSD | `ODJI SDR A1 5865M | -74DBM | PAL BW | H1178035 U13904` |

**The decoder path is live and healthy.** PAL sync, the line counter, the
canvas seqlock and the OSD all run end-to-end at the expected field rate for a
500 ms loop, with no stall (`stall=0`).

**But there is no picture.** An 8-field temporal average is pure noise: the
mean absolute luma difference between consecutive fields is 34–48 levels, and
the average shows no stable structure. `snr_db=0` agrees. Tuning to an empty
frequency (5800 MHz) drops the lock as it should (`hsync` 100 → 11,
`cvbs` 1 → 0, `signal_db` −68), so the detector is reacting to the signal at
5865 — that signal is the ESP32-C5 `rfprobe` wideband noise source from
`esp32-c5-test-vtx.md`, not a CVBS transmitter. The PAL flywheel locks onto the
line-rate periodicity in that noise and renders it.

Two consequences:

- **PAL OTA picture quality is still unverified.** What this run proves is the
  PAL *timing* path on G3; a real PAL VTX is needed for the 24.04 dB host
  figure to be reproduced over the air.
- **`detected` is not a signal indicator.** At 5800 MHz with `hsync=11` and
  `cvbs=0` the status still reported `detected=pal`, i.e. it echoes the forced
  `standard` rather than re-detecting. Signal truth should be read from
  `hsync`/`cvbs`; the daemon should report `detected=unknown` when
  `hsync` is below threshold.

Artifact: `assets/g3-pal-noise-5865-2026-12-10.png` (8-field average).

---

## 13. PAL over the air on G3, and the capture-window trade-off (2026-12-10)

With a real PAL transmitter on A1 (`5865 MHz`) the G3 decodes an actual picture:
`detected=pal`, `hsync=100`, `cvbs=1`, OSD `PAL BW … HOLD`, and a six-field
average shows the scene (a dark object in the middle, texture at the top, a
bright surface at the bottom) instead of noise. This is the first **OTA PAL**
decode on G3; §12 had only the timing path, and the earlier OTA runs were NTSC.

Two bench findings came out of the same run.

### 13.1 Co-channel test transmitter

The ESP32-C5 `rfprobe` (§`esp32-c5-test-vtx.md`) was still powered and painting
on 5865 MHz. With it on, the PAL picture carried a stable diagonal
checkerboard; unplugging it removed that pattern and left only ordinary snow.
Any future OTA measurement must have the C5 unplugged, or run on another
channel.

### 13.2 Capture window: 2× field rate or stable lock, not both

`set-window <bytes>` (new) overrides `analog_iq_bytes()` at runtime and
`window=` in `analog.status` shows the effective value. Measured on G3 with the
profiled daemon, PAL VTX, `host16`, `bw=4`:

| Window | `loop_ms` | `in_mbps` | fields/s | `cvbs` duty | `signal_db` |
|---|---:|---:|---:|---:|---:|
| `0x000f0000` (983,040 B) | 69 | 14.1 | ~14 | mostly 0 | −40 |
| `0x001e0000` (1,966,080 B) | 129 | 15.1 | ~7.6 | ~50 % | −63 |

The loop is dominated by fixed per-window cost (arm/stop + USB round-trip), so
the small window roughly doubles the field rate. But the small window also
drops vertical lock: its snapshots lap the DMA ring and the field-sync
flywheel never sees a clean gap. The large window holds lock about half the
time at half the rate.

**`signal_db` is not a calibrated RSSI.** The same transmitter reads −40 dBm at
983 kB and −63 dBm at 1.9 MB. The reported level depends on the capture length
(partial-fill vs. full-window RMS), so a 20 dB difference here says nothing
about the RF. Calibrating it — or at least reporting `filled/len` — is a
prerequisite for any gain or AGC work.

### 13.3 Killing the daemon strands the AP hook

Twice in this run, `kill <daemon>` was followed by `ERROR: Sparrow2 AP hook ping
failed`; only a fresh `s2_ap_bringup.py` recovered the link. The hook should
either survive a client disconnect (it is a separate task on the AP) or the
daemon should re-arm it instead of exiting. Until then, restart the daemon only
through `odji_analog_start.sh`, and expect a bring-up after any hard kill.

Artifact: `assets/g3-pal-live-5865-2026-12-10.png` (six-field average, C5
unplugged).

---

## 14. Channel identity and the PAL/NTSC question (2026-12-10)

The bench VTX is set to **F7**. In the daemon's table that is **5860 MHz**
(`BAND_FREQ[3][6]`), while `A1` is 5865 and `B8` is 5866 — and `search common`
consistently lands on 5865/5866, i.e. 5–6 MHz high.

Measured A/B on the same transmitter (weak, −67 dBm average):

| Tuned | avg `signal_db` | `hsync` ≥ 90 | `cvbs` |
|---|---:|---:|---:|
| 5865 (A1) | −67 | 5/8 | 3/8 |
| 5860 (F7) | −67 | 5/8 | 2/8 |

A 25 mW FM-CVBS signal is ~10–20 MHz wide, so a 5 MHz tuning error is inside the
passband and does not change the measured level. The goggles therefore **cannot
tell F7 from A1 by signal strength**; the practical rule is to use whatever the
VTX label maps to in the daemon table (F7 → 5860) and not trust `search`, which
picks the strongest bin and lands 5 MHz high.

### 14.1 Why PAL vs NTSC could not be settled here

`detected` is not evidence: with `set-standard` it echoes the forced value, and
the AUTO path only decides at a V-sync where `cur_line > 200 && < 350`.

- A one-shot window is 4–8 ms of signal; a PAL field is 20 ms, so a window
  never contains a whole field and `lines` stays 0 in this mode.
- The streaming path (ap8) does see 100 ms chunks, but it loses samples at the
  M7 ceiling (memo P2), so the measured V-sync gap came out 180k–604k samples
  against the expected 307,200 (PAL) / 256,256 (NTSC).
- Forcing NTSC (976 samples/line) versus PAL (983) at −57 dBm gave 3/12 versus
  1/12 `cvbs` duty — inside the noise of a fading signal.

New status fields make the question measurable instead of guessable:
`lines` (lines counted in the last complete field), `out_h` (240/288),
`vsync_gap` (samples between V-syncs), `hsync_hz` (long-run H-rate over every
processed sample) and `nom_line` (geometry in use: 983 PAL / 976 NTSC).

**The test that settles it:** at −45 dBm or better, let the daemon run ~1 s of
captured samples and read `hsync_hz` — 15,625 is PAL, 15,734 is NTSC. At the
−38 dBm level of §13 this would have been a one-minute measurement; at today's
−67 dBm the ratio is biased low by unlocked lines.

### 14.2 Measured line length settles it

`line_avg` in `analog.status` is the mean H-sync interval in samples x100,
averaged over 4096 lines. It is measured from real sync edges, so it does not
depend on which standard is forced or on the geometry in use.

| Source | Expected @ 15.36 MSPS | Measured (host generator) |
|---|---:|---:|
| PAL | 98,304 | 98,296 |
| NTSC | 97,621 | 97,621 |

The 0.7 % gap between the standards is ~680 units, and the measurement
reproduces the true value to ~8 units, so a single 4096-line block decides the
question. Host tests TEST18/TEST19 pin both numbers.

On device this needs only a locked signal: at 15,625 lines/s a 4096-line block
is ~0.26 s of signal, a few seconds at the current 6 % capture duty. Read
`line_avg` and compare: **98,3xx = PAL, 97,6xx = NTSC**.

---

## 15. M7 stream loop: measured dead ends, and where the cost really is (2026-12-11)

The memo's P2 said the ap8 loop is bound by one uncached 32-bit read per sample
(~4 MSPS). Measured on G3 with the stock loop: **2.8–3.0 MB/s** of phase bytes,
`loop_ms` 523–544, `cpu_usb` 74–88 % (blocked waiting for the M7). Six variants
were built and measured against that baseline on the same boot:

| Variant | `in_mbps` | Phase data correct? |
|---|---:|---|
| stock scalar loop | 2.8–3.0 | yes (`signal_db` −68) |
| `always_inline` on `odji_fm_s8_phase` | 2.8–2.9 | yes |
| 4 samples per 32 B `memcpy` | 1.1 | yes — but the compiler spilled to the stack and emitted a *call* per sample |
| 2 samples per 16 B inline-asm `LDMIA` into registers | 3.7–4.0 | **no** (`signal_db` −115) |
| 2 samples per two `LDRD` | 2.8 | yes |
| 4 samples per four `LDRD` issued back-to-back | 2.8 | yes |
| AP bulk chunk 256 KiB + host read 512 KiB | 8.8–11.9 (worse) | yes |

What this establishes:

- **The loop is compute-bound, not latency-bound.** Issuing four reads before
  consuming any of them changes nothing, so the uncached read is not the
  ceiling; the per-sample discriminator is.
- **The 16-byte `LDMIA` "speed-up" was fake.** It was ~30 % faster *and* the
  phase stream was all zeros (`signal_db` −115 against −68 for the same
  input). `odji_fm_s8_phase` returns early when `mx == 0`, so the zeroed
  samples skipped the division and the LUT — that is where the 30 % came from.
  The same 16-byte load via `memcpy` into a stack buffer produced correct data,
  so the failure is specific to loading directly into registers. Root cause not
  identified; **do not use direct-register `LDMIA` on uncached SHARERAM**.
- **Bigger bulk chunks hurt.** 64 KiB is not an arbitrary default; 256/512 KiB
  dropped host16 from ~15 MB/s to 5–12 MB/s.
- **Therefore the next real win is the division inside `odji_fm_s8_phase`**
  (`(mn << 8) / mx`, one `SDIV` per sample). Replacing it with a reciprocal
  table is the only change that attacks the measured bottleneck; read-side
  work (LDRD, bursts, prefetch) is exhausted.

### 15.1 The throughput ceiling is the memory path, not the arithmetic

To size the remaining headroom, the discriminator was replaced by a stub
(`(i1 - i0) >> 5` — not a demodulator, only a cost probe) and the same ap8 loop
was measured on G3:

| Phase function | `in_mbps` |
|---|---:|
| real `odji_fm_s8_phase` | 2.8–4.1 |
| stub (no multiplies, no division, no LUT) | 4.3–4.9 |

Removing **all** per-sample arithmetic buys at most ~1.4x, so the uncached ring
read plus loop overhead caps the loop at ~5 MB/s. Replacing the `SDIV` in
`odji_fm_s8_phase` — the lever §15 pointed at — can therefore win at most ~20 %,
not the 2–4x the memo hoped for. Realtime on the M7 path (15.36 MB/s of phase)
is out of reach by micro-optimisation; it needs a different data path.

### 15.2 `bw=3` wedges `host16` as well

§11 recorded the wedge on `ap8`. Repeated on `host16` at 5685 MHz:
`set-bw 3` → `in_mbps` 0.0, `frames` 0, `signal_db` −110; `set-bw 4` did **not**
recover (`loop_ms` 1155, `in_mbps` 0.0). A fresh bring-up was required. The
wedge is a property of the DFE retune, not of the demod route.

---

## 16. Channel centering, the four-antenna survey, and 30.72 MSPS (2026-12-11)

### 16.1 The channel label is off by 5–7 MHz

The VTX is labelled **R2** on the Eachine Moneagle, which is 5695 MHz in the
daemon table. Fine-scanning ±8 MHz in 1 MHz steps on the G3:

| Tuned | avg `signal_db` | `hsync` ≥ 90 |
|---|---:|---:|
| 5680 | −69 | 0/3 |
| 5685 | −71 | 1/3 |
| **5690** | **−57** | **3/3** |
| 5695 (label) | −74 | 0/3 |
| 5700 | −92 | 2/3 |

`center 8` then locked **5688** and took the level from −60 to −40 dBm. This is
the same class of error as F7 (table 5860) decoding best at the 5865 bin: a
5–7 MHz mistune costs ~20 dB and the vertical lock, so the label alone is not
enough to tune this hardware.

New command: **`center [span]`** (default 6 MHz, max 20) — fine-scans
±span MHz in 1 MHz steps with `CMD_SCAN_CH` (tune + 2 ms capture + per-chain
RMS in one command), then tunes the strongest bin and re-locks the demod.

### 16.2 All four G3 chains

`ant-survey` probes every single chain (RX0, RX1, ANT2, ANT3) and all six
2-chain pairs — 10 combinations — and reported **0x09 (RX0 + ANT3)** as the best
pair at this spot (RMS 14512). The dump engine packs at most two chains into
the 64-bit word pair, so four simultaneous chains are not possible; the survey
plus `div03`/`combine03` is the practical "use all four" path.

Field rate at `bw=4`, `host16`, 983 kB window, 5688 MHz:

| Antenna mode | fields/s | `cvbs` |
|---|---:|---:|
| single ANT3 (0x08) | 12.5 | 5/8 |
| `div03` (0x09) | 16.0 | 3/6 |
| `combine03` (0x09) | 15.3 | 2/6 |

### 16.3 30.72 MSPS (`bw=5`) is decodable in principle, useless in practice

`set-bw` now accepts 5. At `bw=5` the capture window holds 2 ms of signal
instead of 4 ms, so:

| bw | fields/s | `cvbs` | `signal_db` |
|---|---:|---:|---:|
| 4 (15.36 MSPS) | 16.0 | 3/6 | −88 |
| 5 (30.72 MSPS) | 17.3 | **0/6** | −38 |

The extra fields are spectrum-mode updates; vertical lock never survives the
gap, so `bw=5` is not usable for video. It does not wedge like `bw=3`, but it
also does not help.

---

## 17. Gap-tolerant flywheel: first attempt, offline (2026-12-11)

> **Superseded:** the first TEST20 compared two effectively contiguous feeds
> and indexed interleaved IQ incorrectly. See [the corrected offline experiment](dump-engine-decimation.md).

Motivation (§16): a window is 4 ms of signal every ~60 ms, so only the ~1-in-5
windows that contain a V-sync contribute; the rest stage their ~62 lines and drop
them at the next reset. If the row stayed known across the gap, every window
would land on its real rows.

Change under test: `fm_cvbs_set_gap(d, missing_samples)` — the demod advances
`cur_line` by `missing / nom_line_samples` and keeps `line_unplaced = 0`, so the
next window writes straight into the framebuffer. The daemon can derive
`missing_samples` from the wall-clock gap between windows.

New offline harness **TEST20** feeds the synthetic PAL generator in 4 ms
windows with 57 ms of missing samples (57, not 60, so the slice drifts instead
of hitting the same three-field phase every time) and compares four feeds:

| Feed | windows | rows written | best field PSNR |
|---|---:|---:|---:|
| reset (current behaviour) | 14 | 0 | 7.32 dB |
| gap-aware | 14 | 0 | 7.32 dB |
| continuous (control) | 1 | 288 | 21.69 dB |
| 4 ms chunks, **no** gap (control) | 199 | 219 | 5.23 dB |

Three things came out of it:

1. **The naive prediction does not help yet** — gap-aware and reset are
   identical (7.32 dB best field). Keeping the row is not sufficient on its own.
2. **The harness metric was wrong at first.** The final framebuffer belongs to a
   field that ends mid-window, so comparing it measures interpolation, not
   decoding. Even the "best field" snapshot still reports 0 for the control
   feeds, so the harness itself needs a field-boundary-aware snapshot before its
   numbers can be trusted.
3. **The likely real obstacle is the interlaced half-line offset.** A PAL field
   is 312.5 lines, and the decoder counts whole lines with `cur_line % 312`. A
   half-line per field cannot be represented, so a line count carried across
   several fields accumulates a half-line error per field — exactly the kind of
   drift that would keep rows from landing where they belong. The fix needs
   half-line units (625 per frame) or a V-sync re-anchor whenever one is in the
   window.

**Status:** superseded by §17.1 — the API is now enabled on the `host16` route.
TEST20 is informational (it prints, it does not fail CI).

### 17.1 No-skip intake enabled on `host16`, live-verified on G3 (2026-12-15)

The daemon's `host16` intake no longer calls `fm_cvbs_reset_line()` before every
window. It estimates the gap from the wall-clock interval between two consecutive
captures minus the previous window's own length (the freeze/readout offsets cancel
between neighbouring windows), passes it via `fm_cvbs_set_gap()`, and feeds with
`fm_cvbs_push_i16()` on a monotonic sequence. `fm_cvbs_gap()` then advances
`cur_line`/`field_parity` by the true elapsed time, so lines decoded after the gap
land on their real rows instead of being placed backwards from the next V-sync.
Before lock, after a tune/antenna/standard/route change, or when the estimate is
non-positive, `fm_cvbs_gap()` falls back to the reset path by itself.

Observed on Goggles 3 (`e3t_zv902`, fw `01.00.1600` / build `38460`), NTSC VTX at
`5658 MHz` (raceband R1), `set-gain 20`, route `host16`, window `0xf0000` (8 ms),
shm canvas; the radio die carried the volatile L1C2 P1+P3-style patch
(`0x7302af1e`/`0x7302af24` → `0xff`, §POC 1.4) in **both** arms of the comparison,
so the delta is the intake path alone:

| Item | Reset-per-window (before) | No-skip (after) |
|---|---|---|
| Operator visual verdict | rolled / noisy | **clearly better** (less rolling, fewer re-lock artifacts) |
| Capture windows/s | ~11 | ~11.5 |
| Fields completed/s | ~3–4 | ~4.5 |
| `line_avg_x100` vs nominal | ~96385 / 97600 | ~96385 / 97600 (VTX ~1.3 % fast, unchanged) |
| `cvbs` lock | stable | flaps 0↔1 between windows; `video_sticky` holds the last video frame, so the canvas does not flash |

Two things this run settles and one it does not:

1. **The §17 point-3 half-line obstacle did not block the live path.** NTSC
   re-anchors at every V-sync, and the carried `field_parity` is re-measured from
   the V-sync sub-line phase (`fm_cvbs_demod.c`, V-sync handler), so the drift
   TEST20 predicted stays bounded between V-syncs.
2. **The field-completion rate is gated by the windowed feed, not the demod.**
   `frames_completed` still increments on a real V-sync pulse inside a capture
   window (or a flywheel wrap), so ~4.5 fields/s at ~11.5 windows/s is the
   windowed-feed ceiling; the gain is row placement, not rate. A continuous feed
   (DMA kept running, drained asynchronously) is the remaining lever for rate.
3. **Not addressed:** the ~1.3 % VTX rate mismatch. `line_avg_x100` is measured
   but still not fed back into the line timing; feeding it back (the measured-edge
   timing analogue) is the follow-up that would also shrink the between-V-sync
   drift.

### 17.2 Measured-edge timing feedback, live-verified on G3 (2026-12-15)

The §17.1 point-3 follow-up. `fm_cvbs_demod.c` now feeds the measured H-sync
interval back into line timing. A helper `fm_eff_line_samples()` returns
`line_avg_x100 / 100` when a measurement exists and lies within 0.8–1.25× of the
nominal rate, and the nominal rate otherwise — so the change is a no-op until the
signal has been measured. It replaces `nom_line_samples` at the three places that
turn a sample count into a line number across a capture gap: the `fm_cvbs_gap()`
row prediction, the post-gap `skip_line` re-identification, and the flywheel
line-length subtraction. `fm_cvbs_gap()` additionally scales the field-wrap period
by (measured / nominal), so the parity flip and the row clamp land on the true
field boundary; without that the wrap runs ~3.6 lines late on this fast VTX and
the two halves of the gap path disagree.

Observed on Goggles 3 (`e3t_zv902`, fw `01.00.1600` / build `38460`), NTSC VTX at
`5658 MHz` (raceband R1), `set-gain 20`, route `host16`, window `0xf0000` (8 ms),
shm canvas; the radio die carried the volatile L1C2 patch (§POC 1.4) in both arms
of the comparison, so the delta is the timing feedback alone:

| Item | No-skip only | No-skip + measured edges |
|---|---|---|
| Operator visual verdict | clearly better, still rolls/flickers | **slightly better** (less roll) |
| `line_avg_x100` vs nominal | ~96539 / 97620 | ~96539 / 97620 (VTX ~1.1 % fast) |
| Fields completed/s | ~4.5 | ~3.9 (within run-to-run variance) |

The first attempt at this read as "worse", but that run was confounded: the
deployed binary carried the measured-edge edits on the *old* reset-per-window
intake, where the `fm_cvbs_gap()` half is dead code, so it effectively compared
"measured edges + reset intake" against "no-skip + nominal". Re-run on the no-skip
intake it is a modest improvement — which is about what row placement alone can
give.

Two things this settles and one it does not:

1. **The rate mismatch is now fed back** and the between-V-sync drift shrinks with
   it. The roll is reduced, not removed.
2. **Row placement was not the dominant bottleneck.** The picture still rolls and
   flickers because the windowed feed caps the field rate (§17.1 point 2) and a
   per-field mean cannot track per-line crystal jitter. A continuous-drain decoder
   that measures every edge is flawless on the same VTX, not because it assumes a
   better line rate.
3. **Not addressed:** rate and flicker. The remaining lever is a continuous feed
   (DMA kept running, drained asynchronously — the `host16raw`/ap8 route or an
   on-die demod), the rate ceiling §17.1 point 2 already identified.

### 17.3 Continuous feed live: per-field publish, the G3 D-cache, and what is left (2026-12-15)

Three changes stacked on §17.2, all live-verified on Goggles 3 (`e3t_zv902`, fw
`01.00.1600` / build `38460`), NTSC VTX at `5658 MHz` (raceband R1), `set-gain
20`, route `ap8` (continuous 1.5 MB window, ~102 ms of phase), shm canvas.

**Per-field canvas publish in the G3 experiment (`6a264d4`).** The ap8 loop used to publish the shm
canvas once per `DEMOD_S8` command, i.e. ~1.6/s regardless of how many fields the
command completed. `draw_video_frame()` is now factored out of `render_canvas()`
and `publish_video_field()` publishes each completed field inside
`process_phase_frame()`, with the ap8 push chunked at 0x40000. Canvas publish rate
went 1.6/s → 10.2–11.5/s, tracking the field rate. Operator verdict: "way smoother,
still stuttering every ~1 s".

**G3 D-cache unblocked (`bdfc659`).** The quiet-window question for G3 was open
because the G3 M7 images in the archive are PRAK/TBIE-encrypted and decrypted
only on-device. `quiet_window_probe.py` settled it empirically instead: on this
unit the 0x73340000..0x733bffff window held across 30 samples while stock's
HARQRAM0 I/Q blocks kept moving 13.3 MB (positive control) — CONFIRMED. With that,
`m7c_range_ok` accepts G3_1400/G3_1600 for the window, the G3 ring-quiet override
applies only when the D-cache is compiled out, and the daemon requests the D-cache
bit by default with a refusal fallback (status `0xe0000005` → clear the bit, retry
once uncached). The refusal path was not exercised live: this unit accepts the bit.

Measured effect of the D-cache itself, manual `demods8` with the daemon stopped:
uncached 4.30 MB/s vs cached 4.73–4.85 MB/s — about **+10 %**, not the 1.9× the
line-fill argument suggested. The field-rate ceiling (~10–11 fields/s) is
unchanged. The large win in the live stack is the publish rate, not the cache.

**Full-stack live verdict:** "slightly better, the video image and the drone UI
is much more recognizable, but the video still stops for a second and then
continues." Fields ~10.6–11.6/s, canvas 11.5/s, `cvbs=1`, `loop_ms` 452–708.

**Video analysis** (12.1 s 1080p HEVC recording, frame-diff curve): two distinct
defects remain.

1. **0.45 s burst+freeze cadence.** Content changes in bursts every 0.43–0.47 s
   — exactly `loop_ms` — each burst ~5 frames (~0.17 s) of real video, then ~0.28 s
   of a held frame. This is the windowed ap8 architecture: each loop delivers ~98 ms
   of signal (~5–6 fields), publishes them in one burst, then blocks ~280 ms on the
   next `DEMOD_S8`.
2. **Dead gaps.** Two stretches (1.9 s and 4.8 s) where nothing changes at all:
   the demod completes **zero fields** (no new vsync), so there is nothing to
   publish. The held frames are valid video, so the demod had locked and then
   stopped producing fields. Cause unidentified: signal loss vs demod wedge vs
   command stall. Instrumenting per-loop `fields_completed` delta + command
   duration is the cheap next step; not done in this session.

**Not observed on this build:** the hook wedging with signal present. The first
D-cache deploy wedged the hook (all commands incl. PING `bulk OUT rc=-110`; radio
die still enumerated) **with the VTX off**; a full bringup recovered it and with
signal the stack ran stable ~40 s. Cause unknown.

### 17.4 Clarity: luma clamps fix the blow-out, banding remains (2026-12-15)

A 12.1 s recording of the shm canvas (Goggles 3, ap8, NTSC VTX 5658) showed the
picture blown out: 58-70 % of display pixels at >=250, 0 % black, saturation
0.025-0.076 despite a "CLR" lock, with the scene detail surviving only as dense
speckle bands torn into ~6 horizontal strips separated by white gaps. A Star Trek
Klingon Bird-of-Prey model in front of the camera acted as the test chart: its
hull plating resolves fine, so RF/demod bandwidth is not the bottleneck; the loss
is placement (tearing), level (blow-out) and chroma (fragmented).

The following describes the historical experiment at `d0bec4d`. The current AP8 code omits the wall-clock estimator because its units were inconsistent and processing stalls can look like missing samples.

1. **ap8 gap carry.** Each `CMD_IQ_DEMOD_S8` restarts DMA, so the phase stream has
   a wall-clock gap between windows that the demod read as contiguous and
   re-placed every line from. `process_phase_frame()` now estimates the missing
   samples from the interval between consecutive calls minus the previous window
   length (host16 no-skip model) and feeds `fm_cvbs_set_gap()` before the chunked
   push.
2. **Luma clamps.** (a) Envelope-collapse floor: on a dark scene the 450 kHz sync
   LPF never reaches true white, `white_level` under-tracks, `glob_span`
   collapses and `comp=(raw-blank)/video_span` inflates, blowing the scene to
   white; floor `glob_span` at 3.5x the per-line sync height when it reads below
   2.8x it. (b) Black-level clamp: a misdetected back-porch window picks up sync
   tip or picture; clamp `blank_avg` to the nominal 0.286-of-envelope blanking
   band +/- margin. The 3.5x floor initially failed host TEST21 (click case,
   d32r2 1.07 dB below atan2); loosening the trigger to 2.8x restored ALL PASS.

Live effect on the canvas framebuffer (pulled from shm): clipped-white 58-70 % ->
**3.4 %**, black 0 % -> **29.7 %**, saturation 0.03 -> **0.23** (colour returns).
Operator verdict "slightly better". The horizontal banding persists: ~2-3
uniform-black rows per field are still unplaced (`fill_black`), i.e. within-window
DMA skips / line placement, which the inter-loop gap carry does not address. That
is the remaining clarity lever.

### 17.5 Per-line horizontal origin lock (2026-12-15)

After §17.4 the operator still saw each line staggered horizontally by 1-2 px.
The per-line horizontal origin is the detected H-sync falling edge, whose sample
position jitters +-1-2 samples with noise/slope. `bf14828` corrects each line's
origin by the negative of its spacing error (gap minus the measured/nominal line
length) — mean-zero, so it removes the stagger without a ramp-lag bias. (A 1-pole
filter on the absolute edge position lagged the ramp and stuck at its clamp,
failing host TEST3 at 19.56 dB; the spacing-error form passes at 23.80 dB.)

Live on Goggles 3 (ap8, NTSC VTX 5658): operator verdict "reduced" on the stagger;
within-band adjacent-row alignment now mostly 0/+-1 px. The horizontal banding
(unplaced rows, §17.4) is a separate defect and remains.

### 17.6 The banding was V-blank mis-detection, not unplaced rows (2026-12-15)

§17.4 attributed the remaining horizontal banding to ~2-3 uniform-black unplaced
rows per field (within-window DMA skips).  Per-field instrumentation added to
locate them (`black_rows`/`black_bands`/`black_y` from an exact 0xff000000 scan
of the output framebuffer at field end, plus `black_short` for short unplaced
lines and `vbi_last`/`vbi_ratio` for the V-blank rows and their sync-to-blanking
ratio) refuted that: `black_short=0` on every sample — there were no unplaced
rows at all.  The black rows were V-blanked rows (`black_rows ≈ vbi_last`), and
they were scattered through the field (13-19 bands, y=0-239), not a contiguous
block at the field top where the vertical interval lives.

The ratio measurement explained it: the mis-detected rows sat at 20-40 % of the
sync-to-blanking range.  Picture, even a very dark scene, sits at or above
blanking level (ratio ~100); only a genuine V-blank/equalising pulse reaches the
sync tip (ratio ~0).  The old trigger (0.4 of the range) therefore mis-fired on
dark active picture and drew it as harsh uniform-black bands.  Tightening the
trigger to 0.15 (`VBI_SYNC_FRAC`, `33ce52f`) collapses the mis-fire band from
0-39 % to 0-14 % and fully-black rows per field from ~23 to ~16, while genuine
V-blank rows are still detected (`vbi_last` unchanged).  Host suites pass.

The residual ~16 scattered black rows are genuine sync-tip-level V-blank pulses
landing mid-field; that is a field-timing/placement question, separate from the
mis-detection fixed here.  The operator also reports the feed now locks and
decodes structured content "sometimes" — the remaining intermittency is on the
signal/lock side, not the level/placement side addressed in §17.4-17.6.

### 17.7 Re-acquire after lock loss, rebuild long gaps, and the RF-margin floor (2026-12-15)

Two further defects were observed on the G3 (ap8, NTSC VTX, R1 5658) after §17.6,
both fixed and live-verified, and a floor was identified that is not a demod bug.

**Lock loss that never re-acquired (`4119e44`).**  After a few seconds of clean
video the demod dropped H-sync (`hsync=0`, `cvbs=0`, `video_live=0`) and stayed
there until a daemon restart — the "picture stops, then the goggles show
*interference* / *connecting to DJI air unit*" cycle the operator reported.  The
goggles messages are a symptom, not the cause: the goggles' own radio loses the
analog lock and falls back to hunting a digital air unit.  On-device the cause was
the slice-threshold envelope: `sync_level` tracks down fast (0.03) and
`white_level` down slow, so during a lock-loss gap `sync_level` sinks below the
real sync tip and the slice threshold can never re-converge, leaving the demod
free-running stuck.  A sustained-unlock reset (after ~0.5 s out of sync, re-run
the min/max envelope capture via `level_init=0`) re-converges the trackers; it is
gated on `ever_locked` so boot convergence is not disturbed (an ungated version
reset every 0.5 s at boot and never locked at all).  Live: lock now holds
`hsync=100 / cvbs=1 / video_live=1` for 24 s+ instead of sticking.  Host suites
pass.

**Wide mid-field black bars (`3c09ca7`).**  With lock holding, the canvas still
showed wide contiguous black bands (fb y 88-96, 107-122, 186-213 — 9/16/28 rows)
that moved between fields.  They were unwritten line ranges: the hook's lap-skips
drop contiguous sample chunks, so the demod misses contiguous lines, and the runs
were too long for `interpolate_missing` (limit 4), so they held the previous
field's pixels and cascaded to black when the gap persisted.  Raising the
smoothing limit to 40 blends mid-field gaps from their two neighbours.  Live:
per-field `black_rows` 40 -> 5, the wide bars disappear, the picture is far more
continuous and colour partly returns.  Host suites pass.

**The remaining floor is RF link margin, not the demod.**  After both fixes the
operator still reported residual V/H sync trouble.  Measuring the rendered canvas
(content rows only, best adjacent-row x-shift) shows H-sync is now mostly stable —
the shift histogram is dominated by 0 (50/87 rows) with only small ±1-2 jitter —
and the V-sync threshold (13.5 us) and field placement are structurally correct.
What moves is the radio: `signal_db` swings -68 to -76 (8 dB) and `snr_db` swings
0 to 13 to 0 between one-second samples, with `black_rows` tracking it (38-62
when SNR is low, recovering when it climbs).  `stall=0` throughout, so it is not a
hook/DMA stall.  At 0-13 dB SNR the FM discriminator clicks, the sync edges jitter,
and the picture degrades and recovers with the link.  This is a link-margin floor:
the demod is doing as well as the SNR allows.  The next lever is the RF path
(VTX placement / channel / power), not further demod change.

---

## 18. The ap8 path cannot be made realtime, and the limit is architectural (2026-12-15)

> **Status:** ⚠️ synthesis. The ap8 ceiling (§18.2–§18.3) is bench-measured on G3
> (§15, §15.1, §17.3) and re-confirmed 2026-12-15: `demods8` returns 4.3 MB/s uncached
> / 4.4 MB/s with the D-cache window, ~6× below the USB wall (§18.4 bench status). The
> host-route depth sweep that §18.4 points to is now done
> ([m7-usb-throughput §12](m7-usb-throughput.md)): depth ≥ 8 reaches the stock-pool
> ceiling, so depth-N is a host-route lever, not an ap8 lever, exactly as this section
> argues. The USB depth observation (§18.5) remains a firmware read of the unit's own
> on-device reader, not a bench sweep.

An implicit question has run through the whole ap8 workstream: *can ap8 ever be a
realtime, low-latency image?* This section answers **no**, and shows the reason is
structural, not a tuning deficit that more effort would close.

### 18.1 ap8 puts the M7 between the radio and the display

The ap8 data path is:

```
DFE → SHARERAM ring → [M7: uncached per-sample reads + serial FM demod] → phase bytes → USB → E3T baseband → canvas
```

The M7 is the slowest element in the chain. Upstream (DFE, ring) and downstream
(E3T baseband, canvas publish) are all faster. Every ap8 variant measured in §15
keeps this shape; the six variants only change the M7's inner loop, never the path.

### 18.2 The measured ceiling is ~3× below realtime

§15 measured the stock ap8 loop at **2.8–3.0 MB/s** of phase bytes, `loop_ms`
523–544, `cpu_usb` 74–88 %. §15.1 then replaced the discriminator with a cost stub
(no multiplies, no division, no LUT) and measured **4.3–4.9 MB/s** — removing *all*
per-sample arithmetic buys only ~1.4×. The uncached ring read plus loop overhead
caps the path at ~5 MB/s. Realtime phase at 15.36 MSPS is **15.36 MB/s**, so the
path sits ~3× short of realtime even with the demod free. §15.1's conclusion stands:
*realtime on the M7 path is out of reach by micro-optimisation; it needs a different
data path.*

### 18.3 The windowed capture adds a burst-and-freeze cadence on top

§17.3 measured the consequence of the M7 reading *windows* instead of a continuous
stream: each `CMD_IQ_DEMOD_S8` loop delivers ~98 ms of signal, publishes ~5 fields
in one burst, then blocks ~280 ms on the next command — a 0.45 s burst-and-freeze
cadence, with dead gaps of 1.9 s and 4.8 s where the demod completed zero fields.
A low-latency image needs a continuous feed; ap8's feed is gapped by construction,
because the M7 cannot drain the ring faster than ~5 MB/s.

### 18.4 USB depth is not ap8's constraint, so depth-N cannot lift its ceiling

The single-transfer wall on the AP bulk pipe (`usb0bulk10`) is **25.5–27.5 MB/s**
([m7-usb-throughput](m7-usb-throughput.md)). ap8's `in_mbps` (2.8) is ~9× *below*
that wall: the USB pipe is not ap8's limit. The limit is the M7's ring read and
serial demod, which sit **upstream** of USB.

USB depth-N pipelining — keeping several transfers in flight to overlap the ~2.3 ms
per-transfer cost — addresses USB transfer *latency*. It cannot lift a ceiling that
is set upstream of USB. Depth-N might trim ap8's USB overhead marginally, but it
cannot move the ~5 MB/s M7 ceiling, so it cannot make ap8 realtime. **This is why
the depth-N work (§18.5, and the host-route track) is a host-route lever, not an
ap8 lever.** The ap8 depth sweep (run the ap8 route at depth 1/2/4/8) is the cheap
falsification test: if ap8 throughput rises with depth, this section is wrong; if
flat, it confirms the ceiling is upstream of USB.

> **Bench status (2026-12-15, updated):** the "blocked on a VTX / ~14 KiB per call"
> note was a `s2_usb_bench` artifact — that tool wedges the endpoint every run (it
> breaks out of its REAPURB loop without discarding outstanding URBs). Re-run through
> `s2_usb3_ctl`'s async path the picture is clean
> ([m7-usb-throughput §12](m7-usb-throughput.md)):
> **host route** — pure USB hits the ~27–30 MB/s stock-pool ceiling at depth ≥ 8, and
> the live host16raw route rises 16.5 → 23.8 MB/s over depth 1→32, so depth-N *is* a
> host-route lever as claimed; **ap8** — `demods8` is synchronous-only (no depth path
> exists) and measures **4.3 MB/s uncached / 4.4 MB/s with the D-cache window**, ~6×
> below the USB wall. That confirms this section's premise directly: ap8's ceiling is
> set upstream of USB by the M7 demod, and no depth or pool change lifts it. The ap8
> depth-1/2/4/8 sweep as written is not runnable (the route has no depth knob); the
> flat ~4.4 MB/s across cached/uncached is the equivalent evidence.

### 18.5 Firmware observation: the on-device reader holds realtime over the same pipe

Reading the unit's own on-device analog-reader firmware shows a different transfer
discipline. The reader keeps **32 × 64 KiB USB transfers in flight** — a 32-deep
pipeline that resubmits each slot the moment it is reaped — and holds
**~32.768 MB/s**, *above* the single-transfer wall. Two conclusions follow:

- The 25.5–27.5 MB/s wall is **depth-1 transfer discipline, not link capacity**.
  The link enumerates at `5000M` (SuperSpeed); a deep pipeline drives it well past
  the depth-1 number. This confirms hypothesis (A2) of
  [m7-usb-throughput](m7-usb-throughput.md) and its loophole #2.
- A deep pipeline sustains a **continuous realtime feed** over this pipe.

The on-device reader takes I/Q **straight from the radio die** — no M7 demod in the
path. That is the structural difference from ap8, and it is what lets it be realtime.
(The URB depth/size are firmware observations; the ap8 ceiling in §18.2 is the
bench-measured number. The two are not in tension: different data paths.)

### 18.6 Conclusion: low latency means taking the M7 out of the data path

ap8's ceiling is the M7 in the data path. It is not closable by USB tuning (§18.4)
or by M7 micro-optimisation (§15.1, ~1.4× headroom). The low-latency path is a
**host route**: I/Q streams straight to the E3T over USB, and the E3T demodulates
**in parallel** — it is not bound by the M7's serial per-sample loop. The enabler is
the same depth-N USB pipeline observed in §18.5, which breaks the single-transfer
wall for the host route's payload; `host16raw` (61.44 MB/s) is the route that is
USB-bound *at* the wall, so depth-N is exactly its lever.

ap8 remains the "M7 does the work" path: useful for offloading the E3T, but it will
not be a realtime, low-latency image at any tuning. The clarity work (§17.4–§17.7)
improves ap8's picture *within* that ceiling; it does not raise the ceiling.
