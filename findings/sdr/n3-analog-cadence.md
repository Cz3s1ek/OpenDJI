# Goggles N3 analog video at field rate

**Timing comparisons.** The [G3 implementation](https://github.com/tinkerglass-org/tinkerglass-mod-analog/blob/8f1d34b22454f5da540c87a46fb7d7d121500d7b/README.md) targets 59.94 Hz
for NTSC and 50 Hz for PAL, then tracks camera drift on supported panel
clocks. It also distinguishes recording every field from half-rate capture.
A recording's metadata alone cannot verify presentation cadence. Compare
field timestamps, panel timestamps and recorded frame intervals separately.
The G3 clock is shared with other consumers. N3 panel behavior remains
unqualified by this comparison.

**18 December 2026.** A [four-chain N3 report and matching test plan](third-party-sdr.md#four-chain-reception-and-field-timing)
describe a different receiver state from the earlier OpenDJI runs below.
Independent per-field timing and a matched picture comparison remain open.

## Candidate comparisons for the next replay

Source review, 18 December 2026. Hold input bytes and DMA gaps constant.
The [gain controller](https://github.com/raven-analog/raven/blob/e411663bcc9d41129eede4f6e5df1ef04aa383ee/s2/rk_smart_gain.h) tracks peaks across blocks.
The [phase demodulator](https://github.com/raven-analog/raven/blob/e411663bcc9d41129eede4f6e5df1ef04aa383ee/s2/demods/fm_quad/rk_smart_demod.h) includes
impulse suppression and confidence-based tracking. Compare clipping,
reacquisition time, burst lock, false color, edge detail and deadline misses
against the existing decoder. Gain changes need a live comparison or a
controlled signal model. A fixed replay cannot restore samples clipped at
the front end.

These proposals were open at review time. They are separate experiments:

| Question | Upstream proposal | Comparison |
|---|---|---|
| Can wider capture avoid overload? | [G3 bandwidth fallback](https://github.com/raven-analog/raven/pull/78) | 10 MHz default, 20 MHz restricted to qualified G3 profiles. N3 excluded. |
| Does camera lock reduce repeats? | [Camera timing](https://github.com/raven-analog/raven/pull/81) vs [100 Hz scanout](https://github.com/raven-analog/raven/pull/82) | Compare input-to-light delay, repeated fields and tears on the same display. |
| What changes color or cost? | [Gain and color](https://github.com/raven-analog/raven/pull/83), [decode and scaling](https://github.com/raven-analog/raven/pull/84), [deadline scheduling](https://github.com/raven-analog/raven/pull/85) | These changes build on each other. Isolate each stage before attributing a gain to NEON. |

## Earlier survey

**16 December follow-up.** See [N3-01/02](n3-bench.md) for measured
decoder deadlines, the gap suite and antenna simulations. This survey
records the earlier search and the sources behind the experiment design.

14 December 2026 · ZV300 · OpenDJI baseline `3fd8ae0`. No new device run.

**First target:** deliver one fresh progressive image per valid NTSC field.
[DJI](https://www.dji.com/goggles-n3/specs) lists a 1920×1080 display up to
60 Hz. [Interlaced NTSC](https://helpx.adobe.com/ph_fil/media-encoder/desktop/encoding-quick-start-and-basics/video-audio-encoding-compression.html)
provides about 59.94 fields/s (29.97 interlaced frames/s), PAL 50.
Measure actual source cadence and parity first. Some FPV cameras repeat parity.
At exactly 60.000 Hz and 60000/1001 fields/s, one repeated presentation
roughly every 16.68 s is expected. Measure panel timing before assigning blame.

## External evidence

| Project | Observation | Implication |
|---|---|---|
| [OpenN3Display §12](https://github.com/nitinbngowda/OpenN3Display/blob/016d653b10208eb74a65771df4c1348b0698a79f/docs/ANALOG_RESEARCH.md#12-analog-userspace-update) | Stationary A1 NTSC, N3, external version 01.00.09.00. First 300.87 s averaged 59.84 renderer fps, driver drops/repeats +310/+354. Final 301.60 s averaged 59.31, minimum interval 34.2, +341/+548. | Near field rate is plausible. Neither run establishes continuous presentation. Multiple changes and signal variation confound comparisons. |
| [Renderer source](https://github.com/nitinbngowda/OpenN3Display/blob/016d653b10208eb74a65771df4c1348b0698a79f/device/analog-sdr/n3_analog_disp.c#L1069-L1085) | Counts successful VIDEO0 pushes over roughly two seconds. | Trace source field IDs through scanout. Driver totals alone cannot identify which fields the viewer saw. |
| [TamairNV/analog-n3](https://github.com/TamairNV/analog-n3/tree/2b1e34a3c10d744e1d747906d9f21f586363b612) | One 0900 unit, build 29024. Reports AP processing with AUTO 2CH and DUAL MRC. | Compare modes on identical captures. UI labels alone cannot establish coherent combining gain. OpenN3Display describes CP phase output, so record the actual processing path per build. |
| [RAVEN flasher](https://github.com/raven-analog/raven-webflasher) · [djAI](https://github.com/SkinyShark/djAI) | RAVEN marks N3 0900 early alpha with uncertain picture. djAI labels its N3 build untested. | Exclude both from image-quality rankings. |
| [TWGlass](https://github.com/ArkanaDigital/TWGlass) · [ArmasF31](https://github.com/ArmasF31/dji-goggles-n3-pc-stream) | Decoder preview and SHM3 inspection versus PC playback with SoC thermal telemetry. ArmasF31 pairs 01.00.09.00 with internal 10.00.59.41. | Useful instrumentation. Log external version, internal build and incremental separately against the [firmware matrix](../firmware/zv300-firmware-matrix.md). PC streaming latency does not transfer to analog. |
| [O3 study](https://github.com/Rhys-liuliu/dji-n3-o3-research/tree/6c966df1329a140b8d7e9c469b643e916a1a6180) · [compatibility notes](https://github.com/Rhys-liuliu/dji-goggles-o3-compat/tree/919496a6a9e6c329fb80993ab1bb3b47ab7bcf79) | Protocol and release comparisons, no demonstrated N3–O3 link. | Keep stock link capabilities separate from simultaneously sampled analog lanes. |
| [openfpvcast](https://github.com/1Basco/openfpvcast) · [N3Live](https://github.com/brendan779/N3Live) · [DSP notes](https://github.com/pierluigizagaria/sparrow2-dsp-notes) | Phone casting, experimental USB documentation and G3 build 38460 research respectively. | None demonstrates N3 analog display cadence. |

### Evidence update, 16 December

[OpenN3Display §11](https://github.com/nitinbngowda/OpenN3Display/blob/85a09248/docs/ANALOG_RESEARCH.md)
reports 60.0 fps in an earlier full-colour bench. Section 12 describes a
rebuilt userspace baseline. These are different builds and neither report
tracks unique fields through the panel. Section 33.6 reports host recovery
from false lock after sample gaps. The DC tracker in §33.7 still needs
the listed device checks.

[TamairNV](https://github.com/TamairNV/analog-n3/tree/9c30240c) now reports
CP processing at 15.36 MS/s on DUAL 2+3. Record time spent in single-lane
fallback. A hardware encoder's output rate is independent of panel cadence.
The [DVR plan](analog-dvr-design.md) remains a design for OpenDJI.

The [G3 receive cycle](analog-receive-cycle.md) is roughly 507 ms in
the documented modes. Check for periodic gaps separately on the N3.
[TinkerGlass panel pacing](https://github.com/tinkerglass-org/tinkerglass-mod-analog/pull/9)
is also G3 evidence. Measure N3 panel drift before choosing a remedy.

## Antenna experiment

[Local measurements](antenna-paths-and-combos.md) found RXDFE2 and RXDFE3
active on N3 0900. The FCC antenna sheet for ZV300 (exhibit 7755384)
lists four linear antennas, conflicting with OpenN3Display's earlier
LHCP description. Check polarization and orientation in the experiment.
Lane order at the connector remains unresolved. The observed pair
correlation of 0.685 alone cannot determine combining gain without
channel and noise estimates.

All 53 recorded N3 rows report `cvbs=0` across [AP8](analog-matrix-n3-ap8.csv),
[standard](analog-matrix-n3.csv) and [full](analog-matrix-n3-full.csv)
matrices. Even the AP8 diversity row with `hsync=100` gives no picture ranking.

The [host test](clip-diversity.md) has [16 historical reference rows](clip-diversity.csv).
The affected-row count is threshold-sensitive. A GCC 14.2 rerun reported
155 instead of 156 on one row in the [review](https://github.com/LAP87/OpenDJI/pull/72#issuecomment-7762078397).
The reference records the following result.
During a synthetic +30 dB, 10 ms NTSC overload on one lane, switching
reduced affected rows from 156 to 0 and raised PSNR from 21.69 to 25.08 dB.
Clean input stayed at 25.08 dB. This isolates clipping, with a usable backup.
It says little about correlated fades, multipath or weak-signal noise.

[diversity_active()](../../sdr/s2_sdr_daemon.c) requires HOST_I16 or
HOST_I16_RAW and MIMO or DIV. It defaults off. At 15.36 MS/s two complex
int16 lanes cost 122.88 MB/s before overhead versus a [25.60 MB/s N3
bare transport benchmark](rxdfe-and-iq-streaming.md). One signed phase byte per sample costs
15.36 MB/s. Average bandwidth alone cannot guarantee gapless capture.

1. Record paired short IQ windows across yaw angles, weak signal, reflections
   and single-lane overload. Repeat with the same source and geometry.
   Compare fixed ANT2, fixed ANT3, hysteretic selection and coherent combining.
2. Score clipping, signal-to-noise estimate, sync residuals and burst stability.
   Avoid scanning during lock. Switch at blanking when possible and handle
   phase discontinuities. Test delayed sync feedback separately from fast clipping.
3. For MRC estimate delay, relative phase and noise per branch before FM.
   Fall back to selection when coherence fails. Benchmark compute and capture
   gaps on device before moving the chosen algorithm upstream of USB.

## Decoder and display experiment

- Compare DC correction, complex channel filtering and FM discrimination
  on the same IQ. Check broad vertical pulses and saturated colour bars.
  Phase-only transport loses amplitude. The external §12 phasor FIR is a
  separate approximation. Its forced mode cost 9.419–9.608 ms per field
  in seven interval averages. Both soak reports show pf=0.
- Predict line timing, reject spurious vertical resets and gate black level
  from the porch. Test with 6 ms gaps, alternating parity and moving edges.
  Log predicted, concealed and actually received rows separately.
- Start with parity-aware bob, line timing correction, progressive chroma
  attenuation and fused NV12 scaling to VIDEO0. Compare edge-directed
  interpolation only where it improves diagonals. Avoid waiting for a second
  field or smoothing moving objects across fields. Preserve buffer ownership
  until display release and bound the queue to one pending completed field.
- Proposed acceptance test: 30 minutes per condition after warm-up.
  Timestamp capture, decode, submit and presentation with a common clock.
  Use an optical counter and high-speed camera if scanout IDs are unavailable.
  Report unique fields, source gaps, driver repeats, unexplained misses,
  longest freeze, p50/p95/p99 latency, temperature and throttling. Require
  zero unexplained misses in the clean run. Rank degraded runs by recovery
  time, readable detail and motion trails as well as cadence. A 16.68 ms
  field period constrains throughput; measure glass-to-glass latency separately.

## Search coverage

[Inventory](n3-search-2026-12-14.csv) records 75 GitHub repository hits
deduplicated across seven name/description/README queries and 31 entries in the
OpenDJI fork inventory, including renamed repositories, pushed since December 8 UTC (five distinct fork README hashes).
Queries used "goggles n3", "goggles-n3", "ZV300" DJI, "sparrow2" DJI,
"DJI N3" goggles, "e3t_zv300" and "N3" "analog" "DJI" goggles.
Screened README text and followed selected documents and source. Includes
false positives and older projects. Push dates do not date individual findings.
Unindexed work, code-only changes and off-GitHub releases may be missing.
