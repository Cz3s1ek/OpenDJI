# N3-01 and N3-02 · field cadence and antenna decisions

**18 December 2026.** A [four-chain N3 report and matching test plan](third-party-sdr.md#four-chain-reception-and-field-timing)
describe a different receiver state from the earlier OpenDJI runs below.
Independent per-field timing and a matched picture comparison remain open.

14 December 2026 · OpenDJI baseline `ca5b28d` · ZV300 incremental 29024,
internal 10.00.59.41. CPU replay ran on the N3. The antenna comparison
ran on a host. No live RF, panel or glass-to-glass result is claimed.

## N3-01 · one second through the actual E3T decoder

At the original baseline the AP8 daemon consumed 1,572,864 signed phase samples per command
at 15.36 MS/s, or 102.4 ms of nominal input. It renders once after the
command. Even a perfect real-time producer would therefore deliver at most
9.77 canvas updates/s on that path. The default HOST16 route is a separate
path. The AP hook can skip samples when lapped, without reporting the gap.

The experimental N3 daemon flag `--progressive-ap8` implies shared memory
and takes effect during daemon operation on route `ap8`. It processes 16 KiB
at a time (1.067 ms nominal at full rate), publishes on decoder field
completion, declares a discontinuity at command boundaries and avoids
periodic AUTO scans while locked. The USB reader and decoder are still
serial. A slow decoder can stall reception. This is a bench option.
No M7 change, new radio command or permanent configuration is required.

| Offline input | Processing time (ms) | Canvas work included (ms) | V-sync / completed / published |
|---|---:|---:|---:|
| Colour, run 1 | 2008.779 | 107.590 | 60 / 59 / 59 |
| Colour, run 2 | 1989.879 | 101.905 | 60 / 59 / 59 |
| Luma, run 1 | 1523.498 | 107.007 | 60 / 59 / 59 |
| Luma, run 2 | 1518.101 | 101.001 | 60 / 59 / 59 |

The unpaced 15,375,360-byte interlaced NTSC fixture spans 1.001 s. The first
V-sync establishes the origin. Both colour runs ended in colour lock. Clock
samples outside the runs showed four cores at 1.2 GHz. The static executable
read a temporary fixture on the unit and wrote to an in-process RAM canvas.
Timing excludes file reads, USB, display consumer and optical delay.
An earlier fast-math build took 1835–1870 ms in three runs. No default
compiler flags changed. Even luma exceeds real time. Start by profiling
the common per-sample sync and scanline loops, then overlap USB and decode
with a bounded queue. Removing canvas work alone cannot close this gap.

Reproduce from `sdr/` (the two daemon lines run on AArch64, or under QEMU
for functional checks only):

```sh
bash build.sh
gcc -O3 -Wall -Wextra -DODJI_FM_CVBS_TEST fm_cvbs_demod.c rx_diversity.c test_fm_cvbs.c -lm -o /tmp/n3-cvbs
/tmp/n3-cvbs --ap8-fixture > /tmp/ntsc.s8
./s2_sdr_daemon --bench-ap8 < /tmp/ntsc.s8
./s2_sdr_daemon --bench-ap8-luma < /tmp/ntsc.s8
```

The measured fixture SHA-256 was `0cc7f3412b2e1cf2f2443afd504f968d695d05fd584101c40353ce14e0494cd5`.
Regenerate on the same host for strict comparison.

### Counters to compare during a future live run

- `analog.status` reports cumulative shared-memory `ap8_commands`, `ap8_published`
  and `ap8_max_gap_us`. Existing `frames` counts loop activity. `fields`
  resets with the decoder. Since N3-01G, free-running wraps are counted
  separately in `free_wraps` and do not increment `fields`.
- Canvas reserved words 1–3 carry the decoder field ID, low monotonic
  microseconds at render entry, and decoder epoch. Epoch zero disables
  tracking. Both header and pixels are now inside the seqlock.
- `sdr-view.log` reports 120-observation checkpoints. For each epoch,
  estimate distinct IDs/s as (seen − duplicates − 1) × 1e6 / elapsed_us.
  `skipped` counts unseen decoder IDs after the first observation.
  `max_age_us` ends at repush return. Failed or unavailable repush calls
  are separate. A 32-bit microsecond clock wraps in ~71.6 minutes.
  Use shorter runs. Start the daemon before the viewer and use a clean
  staging directory to avoid old shared-memory files.
- Test actual panel cadence with an optical counter. A decoder ID may
  contain interpolated or stale rows. Neither a HAL success nor a fresh
  decoder ID proves fresh source content or a displayed frame.

## External code review

- [OpenN3Display CP discriminator](https://github.com/nitinbngowda/OpenN3Display/blob/016d653b10208eb74a65771df4c1348b0698a79f/device/analog-sdr/s2_cp_hook_n3.c#L412-L450)
  averages adjacent complex samples per lane, accumulates each lane's
  lag-one dot and cross products, then extracts phase. Constant branch
  phase cancels independently. This differs from weighting complex
  voltages using calibrated channel and noise estimates.
  [The daemon](https://github.com/nitinbngowda/OpenN3Display/blob/016d653b10208eb74a65771df4c1348b0698a79f/device/analog-sdr/s2_sdr_daemon_n3.c#L4094-L4180)
  separates ingestion and decoding with a ring, suppresses stale probes
  and backs off probing during lock. [NV12 FPS](https://github.com/nitinbngowda/OpenN3Display/blob/016d653b10208eb74a65771df4c1348b0698a79f/device/analog-sdr/n3_analog_disp.c#L1069-L1085)
  counts successful submissions.
- [TamairNV's 10.24 MS/s AP path](https://github.com/TamairNV/analog-n3/blob/2b1e34a3c10d744e1d747906d9f21f586363b612/sdr/s2_ap_hook.c#L1679-L1749)
  estimates relative phase from sparse complex correlations, smooths them
  and rotates in 90-degree steps. A 2:1 energy imbalance favours a single
  lane. [The hybrid controller](https://github.com/TamairNV/analog-n3/blob/2b1e34a3c10d744e1d747906d9f21f586363b612/sdr/s2_sdr_daemon.c#L4753-L4770)
  uses gain history and dwell time to favour a single lane in strong
  conditions and dual when weak. [Viewer telemetry](https://github.com/TamairNV/analog-n3/blob/2b1e34a3c10d744e1d747906d9f21f586363b612/mods/mods/sdr-view/sdr_view.c#L2395-L2450)
  tracks sequence gaps and repush costs. [Its 20 MHz probe](https://github.com/TamairNV/analog-n3/blob/2b1e34a3c10d744e1d747906d9f21f586363b612/sdr/s2_sdr_daemon.c#L2390-L2415)
  checks four tick counters but ultimately picks one pair. This code
  alone does not establish four live N3 streams.

## N3-02 · [36 matched synthetic trials](n3-pairs.csv)

Regenerated on 16 December with N3-01G and GCC 16.2.1 at `-O3`.
Run `/tmp/n3-cvbs --n3-pairs`. Each method sees identical synchronous
12-bit IQ within each case. Four NTSC fields, fixed seed, nominal amplitude
750, independent component noise σ=150. The second branch has 1.65 radians
of phase offset. Tests separately reduce the first amplitude to 12%, overload
it by 25× in the final quarter, or delay branch 3 by three samples.
PSNR and chroma error score the final framebuffer against the reference.
These short deterministic tests are sensitive to line placement.

| Luma PSNR (dB) | Balanced | Fade 2 | Clip 2 | Delayed 3 |
|---|---:|---:|---:|---:|
| Power selection | 23.27 | 23.65 | 12.88 | 23.27 |
| Quadrant rotation | 23.68 | 22.76 | 22.11 | 7.12 |
| Differential sum | 23.94 | 23.30 | 21.51 | 22.68 |
| Guarded differential | 23.94 | 23.65 | 23.65 | 22.96 |
| Four simulated branches, known gains | 24.36 | 24.28 | 23.27 | 22.61 |

These are independently implemented algorithm comparisons, not executions
of either external binary. The guarded model compares clipping counts,
power and normalized cross-correlation in 250 µs blocks before choosing
the differential sum or one branch. It uses the whole block and applies
one decision across each phase difference. The oracle rows know flat
complex gains only. They cannot undo clipping or unequal delays. The
balanced result trades a small chroma error increase for improved luma.
Check delay compensation and moving edges on longer paired recordings
before promoting a model to the radio.

## Four physical antennas vs four usable inputs

[DJI lists 2T4R](https://www.dji.com/goggles-n3). See also the
[FCC exhibit](https://fccid.io/SS3-TKGSM24/Test-Report/DJI-Antenna-Datasheet-ZV300-Antenna-2024-10-21-7755384).
Antenna numbering at the enclosure has not been traced to DMA lane order.
The [normal route parser](../../sdr/analog_routes.c) accepts one or two
lanes. A separate raw IQ8×4 layout fits four complex samples in the same
eight bytes as dual IQ16. Four feed points, four-way selection, and
simultaneous phase combining are different capabilities.

Rechecked stored December 13 files on the N3 using
`python3 sdr/n3_lanes.py iq8x4 rx0f.iq p8_*.iq q8.iq` (NumPy).
These are archived windows interpreted using the earlier capture notes
and names. No fresh capture metadata was recorded in this run.

- In rx0f and eight p8 windows, lanes 0 and 1 were zero across 133,120
  records. Both remaining lanes varied. Empty rx01/02/03 files are
  inconclusive.
- q8 had apparent activity in the first two lanes only in records
  [20480, 81920). All four odd bytes there stay in −1…1 and the even
  bytes vary widely. Dual little-endian IQ16 is plausible. Exclude this
  mixed-looking window from four-way claims.
- The audit checks for varying, nonidentical streams. Noise can pass.
  A decisive test needs simultaneous counters, verified layout and timing,
  then selective shielding of each physical antenna with a fixed source.
  Measure coherence, delay and independent response before enabling fusion.
  A signal correlation alone cannot predict combining gain without the
  noise covariance and channel estimates.

## N3-01D/E · 16 December follow-up

### Replaying on the N3

Input is synthetic signed phase, 15.36 MS/s. On the N3 build 29024 the
profiled scalar run nearest the median spent 1006 ms decoding rows, of
which 970 ms went to pixels. Canvas rendering cost another 98 ms. The
remaining 918 ms include continuous filtering, sync and slice overhead.
The following are exploratory medians over three unpaced replays of 1001 ms
of colour NTSC on 14 December. No file read time is charged.

| Stage | Processing ms |
|---|---:|
| Scalar with profile counters | 2022 |
| Four-row NEON only, intermediate build | 1329 |
| NEON plus seven-sample sync fast path | 1045 |
| Same plus one worker | 927 |
| Worker on CPU 1, producer on CPU 0 | 916 |

Each vector lane advances an independent line's chroma filter. Short,
unplaced, monochrome and history-dependent lines stay scalar. The producer
drains the two slots on vertical sync, free-running wrap and at the end of
each input slice. This implementation assumes one decoder per process.
The parallel build uses a dedicated pixel worker with a spin then futex
wait. CPU affinity is an offline experiment. Scalar remains the default.

[Timed runs](n3-replay.csv) use 30.03 seconds of input from anonymous RAM.
The trace is buffered in memory and written on the goggles after decoding.
ADB stages the input before the test and retrieves the log afterwards.
The first V-sync sets the origin. Rate spans the first and last published
fields. A late field reached the RAM canvas over 16,683 µs after the sample
time of its detected V-sync. Percentiles use nearest rank.

- `paced` is unpinned. `solo` uses CPUs 0/1 and 16 KiB slices. The latter
  averaged 59.943 fields/s but missed 212 of 1799 deadlines. The median
  lag was 3.17 ms and the slowest field lagged 107.60 ms.
- `flow` carried queued rows across slices. It increased the tail and was
  dropped. Two earlier overlapping exploratory runs were also excluded.
- `final` on 16 December used the pinned build while another bench session
  had access to the goggles. It reached 26.586 fields/s. Exclude it from
  comparisons. Neither contention nor CPU clocks were measured in that run.

All four traces have continuous IDs, colour lock and 240 reported rows per
field. These counts describe the synthetic replay. They say nothing about
fresh RF samples, panel scanout or end-to-end delay. The three AArch64 QEMU
comparisons between scalar and parallel matched the rolling canvas hashes
for NTSC (13499229167714597943), noisy NTSC (3658749133588042493) and PAL
(17673552623786277211). The N3 also matched the first hash. The hash includes
the HUD and covers only visible canvas pixels. Real scenes remain untested.

From `sdr/`, build the fixture with the host command above. With exclusive
use of the test device, select its current transport ID from `adb devices -l`.
Modes are `scalar`, `profile`, `neon`, `parallel` and `pinned`. The launcher
accepts extra executables for the short comparisons. Only the first gets
the paced run. Use the complete NTSC fixture for that run.

```sh
ODJI_CVBS_MODE=pinned bash build.sh
ODJI_ADB_TRANSPORT="$transport_id" ./n3_replay.sh /tmp/ntsc.s8 run.log ./s2_sdr_daemon
python3 n3_replay_summary.py run.log
/tmp/n3-cvbs --n3-quad
```

### N3-02 · simulated four-way combining

[Five matched cases](n3-quad.csv) compare two inputs with four using
signal-derived decisions. Compared with the guarded pair, the four-way
model improved luma PSNR by 0.38 dB balanced, 0.63 dB with fade or clipping
and 1.29 dB with a delayed branch. Chroma error rose slightly in the last
three cases. Two silent inputs produced zero gain. Trials contain only
three completed fields each.

In three more stored IQ8×4 windows (b1–b3, 49,152 records total), the first
two lanes were zero. The first 20,480 records of mode A and B were identical
and included a sentinel. Exclude them. The 53 rows in the three existing
N3 analog matrices all report cvbs=0. No live four-way ranking follows.
For a new capture, retain rate, lane layout, simultaneous counters, sample
gaps and a selective attenuation test per antenna. Compare the best single,
the pair and all four on the same captured samples.

### Integration priorities before N3-01F/G on 16 December

1. Reconcile [#83](https://github.com/LAP87/OpenDJI/pull/83) with
   [#73](https://github.com/LAP87/OpenDJI/pull/73) offline. There is a
   merge conflict in s2_sdr_daemon.c. Keep one publish per field ID and
   count received, interpolated and repeated rows separately. Preserve
   colour and measure recovery after deliberate gaps in both standards.
   [OpenN3Display §33.6](https://github.com/nitinbngowda/OpenN3Display/blob/85a09248/docs/ANALOG_RESEARCH.md)
   reports a false horizontal lock after gaps in host replay.
2. On the next exclusive N3 bench, measure source sample counters and
   sustained phase throughput before timing the display. The [G3 AP8
   measurements](https://github.com/LAP87/OpenDJI/blob/fbbe67ea/findings/sdr/analog-intake-chroma-snr.md)
   of roughly 4.4 MB/s fall short of 15.36 MB/s. Test this separately on N3.
   [TamairNV](https://github.com/TamairNV/analog-n3/tree/9c30240c)
   reports co-processor DUAL 2+3 at 15.36 MS/s. Check whether dual stays
   active throughout each trial because the daemon can fall back to single.
3. Repeat with a moving source for five minutes. Log source gaps, late
   canvases, consumer duplicates, missed IDs and observed panel changes
   separately. Target one unique update per NTSC field (60000/1001 Hz)
   with zero misses. A DVR frame count cannot establish this.

## N3-01F/G · offline integration, 16 December 2026

Combined [#73](https://github.com/LAP87/OpenDJI/pull/73) at `cc32856`,
the local SIMD work at `27cfbd9` and selected decoder and publication
changes from [#83](https://github.com/LAP87/OpenDJI/pull/83) at `fbbe67ea`.
The final integration also includes the G3 transport measurements, the
HOST16 estimator from #77 and the channel-change behavior from #74.
The retune overlay holds the previous frame until lock or timeout.
The G2 fullscreen path reuses its own display callback for timing and
pushes only once. No goggles were used for this stage.

### F · shared-memory publication

Both the progressive reader and the buffered AP8 shared-memory path use
`consume_ap8`. The latter walks the received buffer in 16 KiB steps.
Only that function publishes completed video fields on those paths.
The outer loop can still draw meters before lock. File-backed output
keeps the previous rate limit. A buffered command can publish several
fields in a burst. Publication does not guarantee that the viewer saw
each field.

The AP8 time estimator in [#83's daemon](https://github.com/LAP87/OpenDJI/blob/fbbe67ea/sdr/s2_sdr_daemon.c)
multiplies elapsed microseconds by samples per second and divides by
1,000. That overstates elapsed samples by 1,000×. Even a corrected time
conversion would include local processing delays. Within a command the
decoder treats the slices as contiguous. Each new command declares an
unknown discontinuity. Known missing sample counts can be supplied with
`fm_cvbs_set_gap`. Silent producer skips remain undetectable from byte
counts.

| Synthetic input | 16 KiB | Buffered, continuous | Buffered, unknown gap per command |
|---|---:|---:|---:|
| NTSC, 60 vertical edges | 59 | 59 | 56 |
| NTSC, 8 dB, 10 edges | 9 | 9 | 9 |
| PAL, 10 edges | 9 | 9 | 9 |

The table shows published fields. All 18 AArch64 QEMU runs passed after integration.
For each input and mode the scalar and parallel canvas hashes matched.
The first two columns also matched across read sizes. Every publish
advanced the shared sequence by two with the expected epoch and field
ID. PAL had colour lock on eight of nine publications during automatic
standard acquisition. In the last column no samples were physically
removed. The same bytes were marked discontinuous every 1,572,864
samples. Three NTSC fields failed to qualify after a restart. This is
a real limitation of the current placement policy, even with zero ID
errors. Obtain sample continuity evidence before trying to recover those
fields. A synthetic timed QEMU run also produced 1,799 ordered records
with 240 decoded rows each. Emulator timing is irrelevant to N3 speed.

### G · sync recovery and row accounting

- The decoder uses measured line timing for gaps and small horizontal
  origin corrections once 4,096 credible line intervals are available.
  Unknown gaps discard coverage and chroma history. A partial interval
  cannot change the auto-detected standard.
- An early broad pulse is rejected. A sustained low level cannot retrigger
  vertical sync merely because the cooldown expired. After 32 missed
  horizontal edges following a completed field, restart level estimation.
- A smoothed sync pulse height protects against dark-scene gain collapse.
  Applying a clamp to individual lines reduced the 10 dB test from 21.91
  to 21.76 dB. The smoothed version restored 21.91 dB. The 25 dB colour
  and PAL tests measured 25.01 and 24.04 dB respectively.
- Interpolate up to 40 missing rows between picture rows. Limit one-sided
  repairs to four. `rows_decoded`, `rows_interpolated`, `rows_held` and
  `rows_blank` partition `field_height`. Held rows include initial pixels
  without an earlier picture. Exact-black pixel rows are a separate
  diagnostic. A decoded row is not proof of uninterrupted radio input.
- The paced logger adds interpolated, held and blank counts. The summary
  validates their total and still accepts legacy records. Earlier device
  timings and hashes above describe the previous build.

The host suite injects ten gap lengths both with and without a sample count
for each standard. All 40 recovered by the fixed comparison point at the
sixth vertical edge. Minimum recovered luma PSNR against the uninterrupted
decode was 65.41 dB NTSC and 68.00 dB PAL. These are recovery comparisons,
not source-image PSNR or worst-case recovery times. Extra cases cover
false H/V pulses, burst loss and return, flat input across a free-running
wrap, dark picture vs blanking, clipping and the 40/41-row repair boundary.

### Reproduce without a device

From `sdr/`, using GCC, Clang, LLD and qemu-aarch64 on the host:

```sh
gcc -O3 -Wall -Wextra -DODJI_FM_CVBS_TEST fm_cvbs_demod.c rx_diversity.c test_fm_cvbs.c -lm -o /tmp/n3-cvbs
/tmp/n3-cvbs --n3-sync
/tmp/n3-cvbs --timing
bash test_n3_ap8.sh
python3 test_n3_replay_summary.py
```
