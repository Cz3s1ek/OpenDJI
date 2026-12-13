# Goggles 2 analog video bench

**Live internal-receiver picture verified on 2026-12-13.** The G2 radio die
(`2ca3:5002` Pigeon, not Sparrow2) now produces decoded analog video end to
end: on-die FM-S8 on Pigeon AP0 → raw USB 3.0 `bulk10` → E3T
`pigeon_sdr_daemon` → `sdr-canvas.shm` → the G2 Micro-OLEDs through the
`mod_sdr_view` + `mod_display_hook` path. First **NTSC colour lock
(`color=1`)** with full 240-row fields. The earlier 2026-12-12 run below was
negative only because the internal die path was not open yet.

On 2026-12-12 the connected unit identified as `e3t_zv900`, Android 9,
incremental 19109. The operator reported a running 5.8 GHz analog camera.
Frequency, standard and received strength were not measured.

## 2026-12-13 — live Pigeon NTSC

| Stage | Result |
|---|---|
| Die ownership | Volatile root on the current build (`10.00.81.84`), see [`findings/sdr/pigeon-zv900-architecture.md`](../findings/sdr/pigeon-zv900-architecture.md) §2d |
| IQ source | RTA7 hook copies 1.5 ms IQ16 halves from `0xFAD40000` into a 128-slot IQ8 ring at `0x0F000000` |
| Discriminator | `pigeon_iq_tx.c` integer FM-S8 on Pigeon AP0 (`127` codes = π rad), streamed over `/dev/usb-ffs/bulk10` (iface 10, ep `0x8b`) at 15.36 MB/s |
| Host demod | `pigeon_sdr_daemon.c` feeds `fm_cvbs_push_phase_i8()` directly into `fm_cvbs_demod.c` (no second atan2) |
| Display | `sdr-canvas.shm` → `mod_sdr_view.so` + `mod_display_hook.so` inside `dji_glasses` (1920×1080 `ARGB8_I32`, GRAP0) |
| Picture | Full `rows=240` fields, first `color=1` NTSC colour lock on the G2 OLEDs |

Still open: sustained frame rate (the burst discriminator is the bottleneck; see
the divide-free `sdr/fm_atan2_lut.c`), and the stock liveview/mdc injection
path ([`findings/mods-and-ui/g2-display-and-liveview.md`](../findings/mods-and-ui/g2-display-and-liveview.md)).

DJI's [Goggles 2 FAQ](https://www.dji.com/support/product/goggles-2) lists no
stock analog video input. This describes the product's supported functions.
It does not settle what a future receiver implementation could do. The
existing [OpenDJI SDR stack](../sdr/README.md) targets Sparrow2 on N3/G3.
The G2 uses Pigeon. This review found no G2 sample producer in the
application code inspected. Do not select an N3/G3 hardware backend for G2.

## Evidence by stage

| Stage | Observation | Boundary |
|---|---|---|
| Input from the actual G2 (2026-12-12) | At 23:14:09 and 23:14:11 CET, analog.status, sdr-canvas.shm, sdr-canvas.bin and capture_*MHz.iq were absent from OpenDJI's default data directory. | Superseded by the 2026-12-13 live run above; at that time the Pigeon die path was not open. |
| Decoder | A continuous synthetic 15.36 MS/s single-channel IQ16 stream produced 102 PAL fields and 123 NTSC fields on the host. | Two separate runs. These are test patterns. |
| Short reference captures | s8_6.iq yielded a 112-line strip. Both lanes of t_a0c.iq yielded 101 lines each. s8_1.iq and s4_3.iq were rejected. | Local shramko-analog-fpv-link demod/data test fixtures at 15.36 MS/s, around 11 ms each. None is a full field or attributable to the attached G2. |
| Display | A 1280×720 H.264 host preview of the test patterns decoded successfully. | No G2 display path was tested. |
| Portability | The preview compiled and linked for Android 9 ARM64 and ran on Linux x86-64. | No installation, firmware change or execution on the goggles. |

## Run the receiver-independent preview

The [preview](../sdr/analog_preview.c) takes an existing, continuous stream
on stdin and writes concatenated P6 frames on stdout. It never opens a radio
or changes a device. Choose the **known** sample layout and sample rate of
your own source. A 5.8 GHz carrier frequency is not the sample rate.

```sh
cd sdr
cc -std=c11 -O3 -Wall -Wextra analog_preview.c fm_cvbs_demod.c -lm -o /tmp/analog_preview
python3 -IB test_analog_preview.py -v

# Example for a known PAL IQ16 recording, one channel, 15.36 MS/s
/tmp/analog_preview iq16 15360000 --pal < camera.iq |
  ffplay -loglevel warning -f image2pipe -framerate 50 -vcodec ppm -i pipe:0
```

For NTSC set the playback rate to `60000/1001`. Omit the standard flag to let
the demodulator choose. The preview emits one line-scaled 640×480 image per
accepted field. This is a diagnostic display with no audio, timestamp recovery,
or latency guarantee. A slow reader can apply backpressure. Use on the bench.

| Format | One time step |
|---|---|
| iq16 | signed little-endian 16-bit I, Q |
| pair0 or pair1 | signed little-endian 16-bit I0, Q0, I1, Q1. Select the corresponding channel. |
| iq8 | signed 8-bit I, Q |
| phase8 | signed FM phase increment, 127 units per π |

Supported rates are 15360000 and 7680000 samples/s. The lower rate cannot
represent the full PAL chroma band. Optional flags are `--mono`, `--invert`,
`--pal`, `--ntsc` and `--partial`. Do not concatenate recordings with unknown
gaps. The decoder assumes a continuous clock.

The preview requires two vertical syncs, a period within 4% of nominal,
stable geometry and at least 75% observed active rows. These thresholds
are display heuristics. The optional partial mode emits a diagnostic strip
only at EOF if there was no full field, at most one vertical sync and
enough horizontal syncs. Vertical position of the strip is unknown.

| Exit status | Meaning |
|---|---|
| 0 | At least one complete preview passed the checks |
| 1 | No accepted picture |
| 2 | Invalid input, incomplete sample or I/O error |
| 3 | Partial strip only, labelled in the PPM header |

## Remaining hardware test

The missing link is a documented, available G2 sample source. For the first
replay, record the layout, rate, channel count, continuity and provenance.
A useful initial fixture would contain at least 100 ms of uninterrupted IQ
from a known changing test pattern. Confirm the pattern changes with the
camera, that consecutive fields remain synchronized, and that stopping the
source stops new video. Treat on-screen playback and latency as separate tests.
