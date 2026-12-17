# ODJI sensor API (v1)

This document is the contract between the **OpenDJI sensor core** (the
volatile Sparrow2 hook, `s2_sdr_daemon`, `analog_routes`, `fm_cvbs_demod`) and
the **applications** that consume it (heatmap, direction finder, motion
detector, black box viewer, …).

The core owns the hardware. Applications must never open `usb0bulk10`, touch
`RXDFE` registers, or drive the DMA themselves. They talk to the daemon through
the files below (and, in a later version, an optional socket transport).

Version: `odji-sensor-v1` (draft).  All paths are on the device.

```text
/data/local/tmp/odji/
  analog.cmd        host -> daemon commands (append-only)
  analog.status     daemon -> host state (atomic replace)
  ant-survey.csv    daemon -> host per-chain/per-pair survey (atomic replace)
  capture_<MHz>MHz.iq   raw int16 I/Q capture (8 bytes per sample pair)
  sdr-canvas.bin    decoded video / FFT canvas
```

`analog.cmd` is append-only.  `analog.status`, `ant-survey.csv` and the
canvas are written to a temporary file and renamed, so a reader never sees a
partial file.

---

## 1. `analog.status`

Key/value lines, one per line, `key=value`.  Unknown keys must be ignored by
clients so new fields can be added without a version bump.

| Key | Type | Meaning |
|---|---|---|
| `link` | 0/1 | daemon considers the link usable |
| `armed` | 0/1 | reserved |
| `signal_db` | int dBm | current demodulated signal estimate |
| `temp_c` | int | SoC temperature |
| `frames` | int | frames rendered since start |
| `uptime_s` | int | daemon uptime |
| `die` | string | `Sparrow2-USB3-5G` |
| `route` | enum | `host16`, `host16raw`, `host8`, `ap8`, `raw` |
| `ant_mode` | enum | requested antenna mode name (`auto`, `div13`, `combine:0x05`, …) |
| `ant_role` | enum | `single`, `mimo`, `div`, `combine` |
| `ant_mask` | hex | effective RXDFE mask, e.g. `0x000c` |
| `ant_word` | 0/1 | lane used by single-lane routes |
| `ant_rms` | list | last AUTO scan, `rms;rms;…` |
| `ant_scan` | list | last AUTO scan, `0xMASK:rms;0xMASK:rms;…` |
| `ant_survey_n` | int | rows in the last survey |
| `ant_survey_best` | `0xMASK:rms` | strongest row in the last survey |
| `diversity` | 0/1 | operator setting (`set-diversity`) |
| `div_active` | 0/1 | 1 when the configured route/antenna can use the selector |
| `div_lane` | 0/1 | lane currently selected |
| `div_switches` | int | lane changes since the setting was enabled |
| `div_blocks` | int | decision blocks processed |
| `div_clips` | `n;n` | cumulative clipped samples in lane 0;lane 1 |
| `hsync` | 0..100 | H-sync lock score |
| `cvbs` | 0/1 | decoded video present |
| `video_sticky` | 0/1 | video has locked and is held across transient unlocks |
| `video_live` | 0/1 | the current capture produced a fresh video field |
| `air_model` | string | `Sparrow2-Internal-SDR` |
| `air_sw` | string | hook build tag |
| `air_hw` | string | `Sparrow2-RXDFE` |
| `scan_mask` | 22 hex chars | 88-bit channel scan mask |

`ant_mode` is the **requested** mode.  `ant_mask` is the **applied** hardware
mask.  They differ on N3 when a G3-only mode falls back to `0x0c`; this is
intentional and lets a client show the fallback.

Example:

```text
route=host16
ant_mode=div13
ant_role=div
ant_mask=0x000a
ant_word=0
ant_scan=0x0001:33;0x0002:31;0x0004:640;0x0008:567
ant_survey_n=10
ant_survey_best=0x000c:653
hsync=100
cvbs=1
```

---

## 2. `analog.cmd`

Append one command per line.  The daemon processes new lines on its next loop.

| Command | Arguments | Effect |
|---|---|---|
| `set-mode analog` | `band <A..X> ch <1..8> freq <MHz>` | tune and enter analog |
| `set-mode digital` | — | restore stock digital mode |
| `set-route` | `host16`, `host16raw`, `host8`, `ap8`, `raw` | select demod route |
| `set-antenna` | mode name or raw mask | select chains/role |
| `set-diversity` | `0` or `1` | off (default) / clipping-aware per-block lane selection on `host16`/`host16raw` with `mimo*` or `div*` |
| `search` | `common` or `all` | 47/67-channel scan |
| `ant-scan` | — | probe single chains, update AUTO |
| `ant-survey` | — | probe every single + every pair, write CSV |
| `capture` | — | one raw capture with the current `ant_mask` |
| `ant-stream` | `<hz>` | draft: periodic stats stream |
| `ant-aoa` | — | draft: coarse bearing estimate |
| `blackbox` | `start|stop|trigger|save` | draft: raw I/Q ring buffer |
| `motion` | — | draft: variance/correlation metrics |

### Antenna modes

The full set is defined in `sdr/analog_routes.h`.  Accepted forms:

```text
auto
ant2 ant3 rx0 rx1
mimo div combine
mimo01 div01 combine01
mimo02 div02 combine02
mimo03 div03 combine03
mimo12 div12 combine12
mimo13 div13 combine13
0xNN
mask:0xNN
div:0xNN
combine:0xNN
```

`xx` is the pair label: `01` = RX0+RX1, `02` = RX0+ANT2, `03` = RX0+ANT3,
`12` = RX1+ANT2, `13` = RX1+ANT3, `23` = ANT2+ANT3.  `mimo`/`div`/`combine`
without a suffix are the `23` pair.  A mask with one or two bits in `0x0f` is
valid; three- and four-chain masks are rejected.

---

## 3. `ant-survey.csv`

Atomic CSV written by `ant-survey` (daemon) or printed by
`s2_usb3_ctl antsurvey`.

```text
# ODJI antenna survey freq=5805 target=n3
mask,kind,rms0,rms1,corr_permille,sign
0x0004,single,29,0,0,0
0x0008,single,1914,0,0,0
0x000c,pair,653,651,449,1
```

| Column | Meaning |
|---|---|
| `mask` | RXDFE mask, hex |
| `kind` | `single` or `pair` |
| `rms0` | DC-removed RMS ×10, lane 0 |
| `rms1` | DC-removed RMS ×10, lane 1 (0 for singles) |
| `corr_permille` | normalized cross-lane correlation ×1000, −1000..1000 |
| `sign` | +1 in-phase, −1 anti-phase, 0 for singles |

Statistics use the **last quarter** of each capture and retry short captures
three times, because the stock receiver is gated on a ~51 ms on / ~60 ms off
duty cycle and the first DMA beats can contain ring priming or stale
single-lane data.

---

## 4. Draft: `ant-stream`

The first application milestone only needs polling.  A future `ant-stream
<hz>` command will publish one JSON object per line, e.g. to
`/data/local/tmp/odji/ant-stream.jsonl`:

```json
{"t": 12.345, "mask": "0x000c", "kind": "pair", "rms0": 653, "rms1": 651,
 "corr": 449, "sign": 1, "hsync": 100, "cvbs": 1}
```

Clients must tolerate unknown keys.  The stream is a convenience; the
authoritative state remains `analog.status` and `ant-survey.csv`.

---

## 5. Draft: `ant-aoa`

A coarse bearing estimate from the phase/amplitude difference between two
chains.  The chains share the LO, but per-chain phase/gain is not calibrated at
the factory, so this is experimental.

```json
{"bearing_deg": -18, "confidence": 0.42, "pair": "0x0c",
 "baseline_mm": 35, "phase_deg": 47}
```

---

## 6. Draft: `blackbox`

The daemon owns the DMA ring, so the black box is a core feature:

```text
blackbox start [seconds] [mask]
blackbox trigger
blackbox stop
blackbox save <path>
```

`start` keeps the last N seconds in a ring; `trigger` snapshots it to
`capture_blackbox_<timestamp>.iq`; `save` copies the snapshot to a host path.

---

## 7. Draft: `motion`

A passive motion metric derived from RSSI/correlation variance over a short
window:

```json
{"motion_score": 0.73, "rms_var": 118, "corr_delta": -0.21,
 "window_ms": 500}
```

---

## 7b. Current application implementations

The first app generation is host-side and deliberately does not add new core
commands yet:

| App | Uses | Core status |
|---|---|---|
| `apps/ant-heatmap` | `analog.status`, `ant-survey.csv` | shipped |
| `apps/ant-compass` | `capture` + host-side phase math | draft `ant-aoa` not required yet |
| `apps/rf-motion` | `analog.status` polling | draft `motion` not required yet |
| `apps/blackbox-viewer` | `capture` snapshot ring | draft `blackbox` (gapless) still future |

This keeps the hardware-facing daemon small while the app layer is explored.
When the host-side behaviour stabilises, the useful parts can move into the
core commands above without changing the app-facing files.

---

## 8. Compatibility and safety

- **Receive-only.**  The hook hard-blocks TXDFE.  Applications must not add
  transmit paths.
- **N3 vs G3.**  N3 has only `0x04`/`0x08` and the `0x0c` pair.  G3 adds
  `0x01`/`0x02` and the mixed pairs.  Clients should read `ant_mask` and the
  survey `target=` header rather than assuming four chains.
- **Atomic files.**  Readers should retry on an empty or partial file; the
  daemon writes to `*.tmp` and renames.
- **No direct USB.**  Only one process may own interface 10.  The daemon is
  that process; apps use the files above.
- **Versioning.**  Additive keys/columns are allowed in v1.  A breaking change
  becomes `odji-sensor-v2`.
