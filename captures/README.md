# Captures — raw I/Q from the Goggles 3 Sparrow2 for offline (VTX-less) testing

Raw I/Q recorded over the `usb0bulk10` pipe (`2ca3:1020`, iface 10) with the AP hook
streaming the RXDFE dump ring, then `adb pull`ed to the PC. Purpose: run the decoders
(ap8 `demods8`, host16raw, `fm_cvbs`) offline without a live VTX.

All files below were captured **2026-12-15** on Goggles 3 `e3t_zv902` build `38460`,
SN `753XM747026X2U`, from an analog VTX on Raceband 1 = 5658 MHz (`nf=0x9a8`, locked,
RXDFE rms ~15.7–19.2 k) — **after a VTX battery switch**, so this is a fresh-battery
reference set. The earlier pre-battery-switch captures were overwritten.

Capture tools (`sdr/s2_usb3_ctl`):
- long stream: `streamraw <total> <ant> <bw> <tap> <out> async <chunk> <depth>`
  (NOT `s2_usb_bench` — that tool wedges the endpoint; see m7-usb-throughput §12)
- one-shot: `iq <out> <len> <cfg> <ant> <sfc>` (`CMD_IQ_CAPTURE`, `cfg=0x103100`
  = RXDFE post-filter 30.72 MSPS DC-removed; `len` capped at 0x1e8000 ≈ 1.95 MiB)

---

## `cap_vtx_5658_iq16.bin` — long stream, single chain

| | |
|---|---|
| Route | host16raw (`CMD_IQ_STREAM_RAW`), `bw=4` (15.36 M), `tap=1` (post-filter), `ant=0x08` (single RXDFE chain 3) |
| Capture | `async 8192 32` (chunk 8 KiB, depth 32) |
| Size | 31,827,520 B = **3,978,440 samples** |
| Requested vs delivered | asked 64 MiB, got 30.4 MiB (`rc=-1`, stream ended early; hook survived) |

### Sample format — dual-IQ16, 8 bytes per sample

The dump engine always writes the **dual-lane** layout, even for a single-chain capture:

```
byte  0..1 : I   int16  little-endian   (lane 0 — the captured chain, real data)
byte  2..3 : Q   int16  little-endian   (lane 0)
byte  4..7 : 00 00 00 00               (lane 1 — dead for a single-chain capture)
```

Lane 1 is zero in 100 % of samples (verified). **To decode:** stride 8 bytes and read
`int16 I, int16 Q` from bytes `[0:4]`; ignore `[4:8]`.

```python
import struct
d = open('cap_vtx_5658_iq16.bin','rb').read()
iq = [struct.unpack('<hh', d[s*8:s*8+4]) for s in range(len(d)//8)]  # [(I,Q), ...]
```

### Caveats

- **Decimated / discontinuous.** Host drained ~4.1 MB/s while the bw=4 DFE produces far
  faster, so the 480 KiB quiet ring overflowed and the hook's `avail > 3/4 ring` skip
  dropped most of the DFE output. Treat the **timebase as approximate** — confirm against
  the decoder's line/field lock, not wall clock.
- **Amplitude blocks.** The file alternates high-amplitude blocks (amp ~1400–1900) and
  low-amplitude blocks (amp ~41–46) in 6 %-of-file segments. The low blocks are **still
  phase-coherent** (dphi mean −0.29, stdev 0.47 — not noise), so the signal is present
  throughout; the amplitude swing is AGC / ring-skip behaviour, not signal dropout.
  Do not gate on amplitude alone.
- **Carrier offset.** Mean dphi ≈ −0.22…−0.29 rad/sample implies a sizeable carrier
  offset at the assumed I/Q rate; verify the VTX is exactly on 5658 MHz and the tune is
  centred before judging demod quality.
- Single-chain (chain 3). For a two-lane reference use `cap_dual.bin` below.

---

## `cap_quad.bin` — one-shot, all four chains (IQ8X4)

| | |
|---|---|
| Capture | `iq … 0x1e8000 0x103100 0x0f 0xffff` (ant mask 0x0f = all 4 chains) |
| Size | 1,998,848 B = **249,856 time-samples × 4 chains** |
| Duration | ~8 ms of signal (≈ half an NTSC field) — one-shot DMA, **continuous, no ring-skip** |

**Format IQ8X4** — 8 bytes per time-sample, four 8-bit lanes:

```
byte 0: I0   byte 1: Q0   byte 2: I1   byte 3: Q1
byte 4: I2   byte 5: Q2   byte 6: I3   byte 7: Q3
```

Each byte is **offset-binary** (mean ~127): signed value = `byte − 128`.
All four chains are live on the G3 (per-lane stdev 116–127, no dead chains — unlike N3
where chains 0/1 were zero).

```python
d = open('cap_quad.bin','rb').read()
frames = [tuple(x-128 for x in d[s*8:s*8+8]) for s in range(len(d)//8)]  # (I0,Q0,I1,Q1,I2,Q2,I3,Q3)
```

**Caveat:** `analog_routes` (the video decoder) **rejects** 0x0f/0x07 — it accepts
single chains or 0x0c dual. IQ8X4 needs the custom decode above (stride 8, `−128`).
Use for antenna comparison / MRC / signal characterisation, not a full-frame decode.

---

## `cap_dual.bin` — one-shot, two chains (IQ16, `analog_routes`-acceptable)

| | |
|---|---|
| Capture | `iq … 0x1e8000 0x103100 0x0c 0xffff` (ant mask 0x0c = chains 2+3) |
| Size | 1,998,848 B = **249,856 time-samples × 2 chains** |

**Format dual-IQ16** — 8 bytes per time-sample, both lanes live (lane-1 zero-frac 0.000):

```
byte 0..1: I0 int16 LE   byte 2..3: Q0 int16 LE
byte 4..5: I1 int16 LE   byte 6..7: Q1 int16 LE
```

This is the format `analog_routes` accepts for a two-lane decode. Continuous (one-shot).

---

## `cap_ant01.bin` / `cap_ant02.bin` / `cap_ant04.bin` / `cap_ant08.bin` — one-shot, single chain each

| | |
|---|---|
| Capture | `iq … 0x1e8000 0x103100 0x<mask> 0xffff`, mask = 0x01 / 0x02 / 0x04 / 0x08 |
| Size | 1,998,848 B each = **249,856 samples** (one chain) |

**Format** — same dual-IQ16 8-byte layout as the long capture, but for a single chain:
lane 0 (bytes `[0:4]`) = I/Q int16 LE real data; lane 1 (bytes `[4:8]`) is dead
(75.4 % exactly zero + small noise, |val| max 2047). Decode by striding 8 and reading
`[0:4]`. `cap_ant08` amp mean ~1868, stdev ~420 (strong chain 3).

Use these for per-chain signal characterisation (all four chains are live on the G3).
`analog_routes` accepts a single chain directly.

---

### Re-capture notes

- Keep each `streamraw` total ≤ ~64 MiB; both the 128 MiB and 64 MiB runs ended early
  (`rc=-1`) but the hook survived and delivered 30–70 MiB.
- For a cleaner continuous reference prefer the one-shot `iq` path (no ring-skip),
  accepting the ~8 ms / 1.95 MiB length cap.
- Lower decimation (`bw=3`, 7.68 M) halves the DFE rate so the host drain keeps up
  better, at the cost of half the I/Q bandwidth.

---

## Offline decode results (2026-12-15, VTX off)

Decoder: `sdr/analog_offline.c` (host build:
`gcc -O2 analog_offline.c fm_cvbs_demod.c analog_routes.c -lm`). It takes the same
route names as the live stack (`host16` / `host8` / `ap8`) and writes a 640×240 PPM.

| capture | route / args | lock | verdict |
|---|---|---|---|
| `cap_vtx_5658_iq16.bin` | `host16 … 15360000 0` | **13 fields, 9 vsync**, color=0 | **best decode** — readable DJI OSD ("…BATT FULL", channel digits) over video, banded by ring-skip |
| same, rate 7.68 M | `host16 … 7680000 0` | 28 fields, 14 vsync, color=0 | more field locks but **more striped / less legible** than 15.36 M |
| `cap_dual.bin` | `host16 … 15360000 1` | 1 field, color=**1** | color locks (green/red fringe) but ~8 ms ≪ 1 field → no full frame |
| `cap_ant08.bin` | `host16 … 15360000 0` | 1 field, color=**1** | color fringe at bottom, too short for a frame |
| `cap_quad.bin` lane 0 | extract `[I0,Q0]` → `host8 … 7680000` | 2 fields, color=0 | decodes; confirms all 4 chains usable after lane extraction |

**Conclusions**

- The offline decode pipeline is **proven on every capture format** (host16 int16,
  host8 int8, and IQ8X4-after-extraction). The long single-chain capture is the only
  one long enough to lock a real frame; the one-shots (~8 ms) are under one 16.7 ms NTSC
  field, so they lock colour/hsync but never a full frame.
- **Field count is not a quality metric here** — the 7.68 M run locks more fields but
  decodes worse than 15.36 M. Judge by legibility, not the `fields=` counter.
- `color=0` on the long capture = colour burst not locked (grayscale OSD); expected for
  a decimated, carrier-offset capture. `ODJI_DISC=1` (D32-R2 discriminator) did not
  change the lock counts.
- The long capture's **carrier offset** (mean dphi ≈ −0.19…−0.29 rad/sample ≈ −0.45…−0.6 MHz
  at 15.36 M) is *not* the readability limiter. Offline I/Q rotation to cancel it
  (swept −0.10…−0.35 rad/sample) raised the hsync counter but did **not** improve the
  visible image — over-rotation collapses the frame to noise. The original `rot=0 @15.36M`
  decode remains the most readable.
- **The banding / partial readability is the ring-skip decimation**, not tuning: the host
  drained at 4–9 MB/s while the bw=4 DFE produced far faster, so the 480 KiB quiet ring
  overflowed and dropped most samples. Offline correction cannot recover dropped samples.
  `color=0` is expected — the source is a monochrome OSD overlay (no camera color burst),
  and the burst would be lost in decimation anyway.
- **To get a fully readable OSD, re-capture with less decimation** (VTX back on): `bw=3`
  (7.68 M) halves DFE production, or raise the drain rate, or take a continuous one-shot.
  The one-shot `iq` path has no ring-skip but is capped ~8 ms (< 1 NTSC field).

---

## `cap_c64k.bin` — re-capture with a larger USB chunk (2026-12-15, VTX back on)

The readability fix was **not** bandwidth or carrier — it was the **USB chunk size**.
Re-captured `streamraw 0x2000000 0x08 4 1 … async 65536 32` (chunk 64 KiB instead of
8 KiB):

| | chunk 8192 (earlier) | chunk 65536 (this) |
|---|---|---|
| drain rate | 4–9 MB/s | **17.6 MB/s** |
| delivered | 30–74 MiB, `rc=-1` | 32 MiB full, `rc=-75` |
| decode lock | 13 fields / 9 vsync | **15 fields / 13 vsync** |
| OSD readability | partial | **clearly better** — "1.75v", "R:1:25", "0.01a", "AI865" legible + video content |

Larger chunks mean fewer `DEV_WRITE`/USB transfers per byte, so the M7 ring-read keeps up
with the DFE far better and the ring overflows (and skips) much less. This is the same
"fewer, bigger transfers" lever §12 describes for the pure-USB path, now shown to matter
on the live DFE route too.

- Size 33,548,928 B = 4,193,616 samples; same dual-IQ16 8-byte layout (lane 0 live).
- Still ~11 % phase-jumps and some low-amplitude blocks, so residual banding remains —
  but the readable bands are wider and the OSD text is legible.
- `bw=3` was tried first and was **worse** (0.55 MiB at 0.10 MB/s, then wedged the hook):
  the lower DFE rate did not help and the reconfig misbehaved. The chunk lever is the fix.
- Carrier rotation (−0.10 / −0.186 rad/sample) on this capture left the lock counts
  unchanged (15/1468/13) — confirms the offset is not the limiter here either.
- Decoded frame: `decode_c64k_chunk64k.png`.

**Takeaway:** for live DFE captures use `async 65536 32` (or larger chunk), not 8192.

---

## `cap_ap8.bin` — ap8 (M7 FM-S8 demod) route: the only COLOURED decode

The raw-IQ routes (host16/host8) are luma-only in practice (`color=0`) because the
colour burst is lost in the ring-skip decimation. The **ap8** route
(`s2_usb3_ctl demods8 0x400000 0x08 0 …`, M7 FM-S8 phase bytes) decodes **with colour**:
green grass, a colour figure, and "4 - 6 2" OSD. The M7 demodulates in real time and
keeps the chroma subcarrier coherent, so `analog_offline ap8` locks colour that the
raw-IQ path never does.

- 2,097,152 B (2 MiB, demods8 cap) = 6 fields / 4 vsync, 3.21 MB/s drain.
- Still banded (the demod ring also overflows/skips), but the coloured bands are
  coherent and the image reads as a real scene — the best offline result on this build.
- Decoded frame: `decode_ap8_color.png`.

**Standard forcing:** `analog_offline` now honours `ODJI_STD=ntsc|pal|auto`
(new `streq_ci` helper + `fm_cvbs_set_std`). On this capture auto and forced-NTSC both
give 640×240; forced-PAL gives 640×288 with more hsync. The VTX standard auto-detect is
unreliable on gapped captures; force it if geometry looks wrong.

**Conclusion:** for the most readable *offline* image use the **ap8** route (colour);
for raw I/Q analysis use host16 with `async 65536 32`. The black bands in every route
are the ring-skip decimation (DFE production ≫ M7/USB drain) and are inherent to the
dump path on this build — a fully clean frame needs the live video path.
## `cap_now_bw4.bin` / `cap_widen_bw4.bin` — stock vs pool-widen hook, bw=4 (2026-12-15, VTX off)

Same command on both hooks: `streamraw 0x4000000 0x08 4 1 … async 65536 32`,
64 MiB, VTX off (noise), one fresh bringup per run. The widen hook is
`s2_ap_hook_g3_pool.bin` (`ODJI_USB_POOL_WIDEN=1`) with `pool widen 8192` applied.

| | `cap_now_bw4.bin` (stock) | `cap_widen_bw4.bin` (widen) |
|---|---|---|
| Drain | 16.21 MB/s | 27.64 MB/s |
| `analog_offline host16 … 15360000 0` | 24 fields, **7 hsync**, 1 vsync, color=0, 640×288 | 24 fields, **57 hsync**, 1 vsync, color=0, 640×240 |

Both are gapped (ring-skip > 0); the widen run locks ~8× more hsync, i.e. more
intact lines per field. Measured drain band, instrumented stream-loop stats and the
remaining levers: `findings/sdr/m7-usb-throughput.md` §13.
