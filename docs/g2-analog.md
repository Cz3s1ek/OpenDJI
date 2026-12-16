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

## 2026-12-13 / 2026-12-14 — live Pigeon NTSC & Route C `VIDEO0`

| Stage | Result |
|---|---|
| Die ownership | Volatile LK mode-0 (`0x214`, `modem-pub_key` omitted) on `10.00.81.84` via [`tools/pigeon/pigeon_patch_analog.py`](../tools/pigeon/pigeon_patch_analog.py) + [`sdr/pigeon_bringup.py`](../sdr/pigeon_bringup.py); `--restore` returns 100% stock |
| IQ source | Read-only RTA7 hook ([`sdr/pigeon_rta7_hook.c`](../sdr/pigeon_rta7_hook.c)) with 4-tier 5-instruction `ubfx` auto-shift (`0/2/4/6`) copies 1.5 ms IQ16 halves from `0xFAD40000` into a 128-slot IQ8 ring at `0x0F000000` via bounded `CMD_STREAM` (44 halves = 66 ms, `ovr=0`, zero watchdog trips) |
| Discriminator | [`sdr/pigeon_iq_tx.c`](../sdr/pigeon_iq_tx.c) `2×`-unrolled `clz`-normalized 16 KiB L1-LUT FM-S8 on Pigeon AP0 (`127` codes = π rad), 92 KB batched writes over `/dev/usb-ffs/bulk10` (iface 10, ep `0x8b`) |
| Host demod | [`sdr/pigeon_sdr_daemon.c`](../sdr/pigeon_sdr_daemon.c) 16-URB async `usbfs` ring + `20 ms` chunk-gap reset feeds `fm_cvbs_push_phase_i8()` into `fm_cvbs_demod.c` (`analog.status`/`analog.cmd` IPC, 2 s lock holdover) |
| Display (Route C) | `sdr-canvas.shm` → [`mod_g2_video0.so`](../mods/mods/g2-video0/README.md) + `mod_display_hook.so` acquires `VIDEO0` (`plane_id=4`, `ARGB8_I32=20014`, `1920×1080`) directly under stock `GRAP0` OSD (`last_rc=0`, 1200+ pushed frames verified live) |
| Picture & Tuning | Full `rows=240` fields, `color=1` NTSC lock verified on G2 OLEDs; `CMD_SET_NF` (`DACR`+`VBAR`-safe) updates all 89 `RTOS` + 43 `X164` DDR slots with `faults=0`, while live R5 (`5804` vs `5826 MHz`) testing showed CEVA `X164` caches its channel in private TCM after boot, so channel changes use `pigeon_patch_analog.py --freq <MHz>` + ~30 s LK reload |
| One-command launcher | [`sdr/g2_analog_start.sh`](../sdr/g2_analog_start.sh) (`--start`, `--status`, `--stop`/`--restore`) |

## 2026-12-14 afternoon follow-up (display soak + X164 5.8 GHz search diagnosis)

- **Fullscreen `GRAP0` display soak verified (`ui_held=1`, zero background flash):**
  `mod_display_hook.so` adds mutex serialization, `odji_display_hook_repush_with_pre()`, and `odji_display_hook_set_hold_ui(1)` (parking `GFX-Client` after boot); `mod_sdr_view.so` opt-in `/data/local/tmp/odji/g2-fullscreen` scales `640×360 → 1920×1080` synchronously in `pre_push` on `dji_glasses`'s exact `g_last_buf` pointer (`setsid` launch avoids `adbd` PTY exit). Live-verified for `1,860+` / `60+` frames (`rc=0`, `health=1`) with zero stock-wallpaper flicker. (Note: suppressing stock `push_frame` or passing copied `frame_buf` structs returns `-1001` at ~240 pushes, and `VIDEO0` plane 4 lies behind the opaque idle `GRAP0` layer.)
- **RTA7 `sh=8` + `7.68 MS/s` decimation + `0x0E8DDC` root cause:**
  Live `mb[11]=peak` / `mb[12]=zero_wait` telemetry showed `zw=0` at `15.36 MS/s`, `pk` swinging `2 → 581 → 29 → 182`, and `live_15m_sh8.png` alternating clean Betaflight OSD with static noise bands. Inspecting `cp.img` revealed `pigeon_patch_analog.py` pinned the 2.4 GHz search list (`0x0E8DC4..0x0E8DDA`) but missed the adjacent 12-entry **5.8 GHz search list (`0x0E8DDC..0x0E8DF4`)** and two 5.8 GHz channel tables (`0x0E8C24..0x0E8C3A`, `0x0E8CA4..0x0E8CD8`) plus trailing `cp_RTOS.bin` slots (`0x2BEDDC..0x2BEE70`). These extra slots are now exposed behind `--lock-all-tables` in `pigeon_patch_analog.py` / `g2_analog_start.sh` (and `7.68 MS/s` behind `--7m68`) for live bench verification.

Still open: runtime CEVA `X164` frequency-change path without LK reload, and the stock `libOmxMdcSenderSink` liveview injection path ([`findings/mods-and-ui/g2-display-and-liveview.md`](../findings/mods-and-ui/g2-display-and-liveview.md)).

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
