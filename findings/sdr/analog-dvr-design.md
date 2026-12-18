# Analog DVR: recording decoded video — design, budget and bench plan

**External evidence, 18 December 2026.** A [draft N3 port](https://github.com/tinkerglass-org/tinkerglass-mod-analog/pull/28)
reports a live transmitter, 60 fields/s and a 1080p H.264 recording at
59.9 fps on build 29024. Picture quality remained under development.
The [G3 recording study](https://github.com/tinkerglass-org/tinkerglass-mod-analog/pull/8)
traces half-rate capture to the recorder waiting for alternate refreshes.
It distinguishes actual capture from retiming the finished file. To test
OpenDJI, compare a changing source counter against decoded frames, file
timestamps, audio drift and stop/start recovery. A uniform timestamp
sequence can hide repeated frames. The scope below is the local design.

**Scope:** design for recording the *decoded* analog video (what the user
sees), not the raw I/Q. No code yet; every number below is derived from the
firmware/clock rates or from the existing host suite, and nothing has been run
on the goggles. The implementation lands as follow-up PRs once the encoder
bench (section 7) is done; the pure helpers (section 6) can land first.

---

## 1. Why record decoded video

The existing capture paths record I/Q ("record now, decode later": the `raw`
route writes `capture_<MHz>MHz.iq`, decoded offline with `analog_offline`).
A DVR records the *decoded* picture — the frame the user actually saw — so a
session can be reviewed without the radio, the demod or the VTX.

The reference analog receiver we run on our own Goggles 3 has a full recording
subsystem: it taps the decoded stream at field boundaries, sanitizes incomplete
access units, and writes an aspect-ratio-aware MP4 file; recording is off by
default in the released build. That behaviour was observed functionally on our
own unit; the design below is original.

This is the biggest remaining parity gap in the analog stack (no DVR/MP4
recording exists today).

## 2. Frame source: what the demodulator already provides

The FM-CVBS demodulator (`fm_cvbs_demod.c`) already has everything a tap needs:

| Fact | Where |
|---|---|
| Output framebuffer `fb[640 × 288]` ARGB8888, one field (240 active lines NTSC, 288 PAL) | `fm_cvbs_demod.h` |
| `frames_completed` counter — increments at every field boundary | `fm_cvbs_demod.h` |
| `row_prev[]` / `rows_last_field` — coverage snapshot of the field that just ended | `fm_cvbs_demod.h` |
| `detected_std` (PAL/NTSC) and the field parity | `fm_cvbs_demod.h` |
| Seqlock publish pattern, proven fence-correct on real SMP | `canvas_shm.h` (backlog 1.6) |

**Tap design.** On every `frames_completed` increment, copy the completed
field from `fb` into a ring of N field buffers (N = 4, ≈ 3 MB of ARGB8888).
The recorder thread drains the ring; a full ring drops the oldest field and
counts the drop (a recorder must never stall the demod loop). The ring put /
take / drop decisions are pure helpers, host-tested like `video_state.h`.

The copy is the same size as one canvas publish (737 KB PAL / 614 KB NTSC),
i.e. ~37 MB/s at the field rate — comparable to the canvas publish that
backlog 1.6 already measures. If the shm-canvas path lands first, the DVR can
publish through a second mmap'd region with the same seqlock instead of a
file round-trip.

**Retune interaction.** During a retune fence (PR #74) no new fields are
produced, so the recording simply contains a gap; the field counter stays
valid and the file remains playable. No special handling.

## 3. Encode and storage budget

| Option | Size | CPU | Verdict |
|---|---|---|---|
| **Raw ARGB8888 frames** | 737 KB/field × 50 fields/s (PAL) ≈ **37 MB/s → 2.2 GB/min** | none (memcpy only) | Too big for `/data` beyond a few minutes; keep as a *verification/debug* dump (mirrors `ODJI_DUMP_CVBS`), not the shipped format |
| **Hardware H.264** | 8 Mbit/s ≈ 1 MB/s → **3.6 GB/h** (4 Mbit/s → 1.7 GB/h) | near zero (offload) | **Primary.** The firmware catalog already carries `codec_h264e_e3t.ko` / `codec_h265e_e3t.ko` and the test binaries `e3t_h264_testenc` / `e3t_hevc_testenc` / `e3t_venc_test` (see `findings/reversing/FUNCTION_INDEX.md`) — the encoder exists on-device, bring-up is a bench step, not a research step |
| **Software encode on the E3T** | same bitrate, software cost | 640×360 @ 25 fps on a Cortex-A53 (~1.8 GHz, thermally drops to ~1.2 GHz) while demod + USB are also running | Feasible only for a simple intra/low-complexity encoder; thermal risk; fallback if the hardware encoder proves unusable from a freestanding process |
| **Host-side encode** | stream frames over USB to a PC | zero on-device | USB already carries the I/Q input; adds a host process and a second transport; only worth it if the on-device encoder fails |

**Container.** Record an **Annex-B elementary stream** on-device (start-code
framed, crash-resistant — a killed recorder leaves a playable prefix, unlike
an MP4 whose `moov` is written at the end). Mux to MP4 **host-side** with an
offline companion tool, following the existing "record on device, process on
host" pattern (`analog_offline`, `iq_inspect`). A minimal on-device fMP4 muxer
is a possible follow-up once the elementary stream is proven.

**Sample aspect ratio.** The 640×240/288 sample grid is not square-pixel; the
reference muxer is aspect-ratio-aware. Our muxer stores a SAR derived from the
detected standard and the configured display DAR
(`SAR = displayDAR / gridDAR`), so players render the picture at the correct
shape. The default display DAR is an open question until verified on-device
(section 7); the SAR table is a pure, host-tested helper.

## 4. Field sanitization

A field is recorded only when it is complete:

- record the field iff `rows_last_field` covers the expected active-line count
  for the detected standard (240 NTSC / 288 PAL);
- fields with interpolated or missing rows are skipped and counted
  (`dvr_skipped=`), never written as a partial picture;
- VBI-blanked lines are recorded as-is (they are part of the signal);
- fields are written in completion order (field parity alternates); the host
  muxer reassembles frames per the detected standard (PAL 50i, NTSC 59.94i).

This mirrors the observed reference behaviour (tap at field boundaries,
sanitize incomplete access units) with our own rules.

## 5. Control plane

| Command (`analog.cmd`) | Effect |
|---|---|
| `dvr-start [path]` | start recording to `/data/local/tmp/odji/<freq>MHz.h264` (default path) |
| `dvr-stop` | flush + close; status reports totals |
| `dvr-status` | print recording state |

`analog.status` gains `dvr=` (0/1), `dvr_fields=`, `dvr_bytes=`,
`dvr_drops=`, `dvr_skipped=`, `dvr_path=`. A config file
(`/data/local/tmp/odji/analog-dvr.conf`: path, bitrate target) follows the
reference's config-file pattern. The daemon stays freestanding: file I/O via
the existing raw syscalls, encoder via raw ioctls (section 7).

## 6. Test plan — host-testable first

Pure helpers in the `video_state.h` pattern, each with a host test:

| Helper | Covers |
|---|---|
| `dvr_ring.h` | ring put/take/drop-oldest policy, drop counting |
| `dvr_au.h` | sanitize decision (coverage → record/skip), field ordering, SAR table per standard |
| `dvr_mux.h` | Annex-B start-code writer; minimal MP4/fMP4 box writer (pure byte writer, host-tested) |

`test_fm_cvbs.c` gains a known field-sequence emitter so the tap + sanitize
logic can be exercised end-to-end on the host (synthetic VTX, no hardware).

## 7. Bench plan — needs the goggles

1. **Encoder bring-up:** run `e3t_h264_testenc` on-device (already in the
   firmware); confirm `codec_h264e_e3t.ko` produces a valid stream; identify
   the device node and the ioctl surface a freestanding process needs.
2. **Storage:** `df` on `/data` — free-space budget for the bitrate targets;
   sustained f2fs write throughput while demod + USB are live.
3. **Geometry:** accepted input strides/resolutions (640×288/240), display
   DAR for the SAR default.
4. **Integration:** `dvr-start` on a locked VTX → file pulls via adb → plays
   on the host; verify field count and gap behaviour across a retune.
5. **Thermal soak:** 10-minute recording while monitoring
   `scaling_cur_freq` / thermal zone (the E3T drops 1.8 → 1.2 GHz under load).

## 8. Open questions

- `/data` free size and sustained write throughput (bench step 2).
- Codec device node + ioctl ABI from a `-nostdlib` process (bench step 1).
- Default display DAR for the SAR (bench step 3).
- Whether the hardware encoder tolerates the demod's variable field cadence
  during transients (drop policy in the tap is the mitigation).