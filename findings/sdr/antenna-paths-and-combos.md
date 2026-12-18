# Antenna paths, chain combos and every way to use them

**18 December 2026.** Separate physical elements, switch positions, active
receiver chains and the sample layout. The [G3 antenna description](https://github.com/tinkerglass-org/tinkerglass-mod-analog/blob/8f1d34b22454f5da540c87a46fb7d7d121500d7b/README.md)
counts six physical elements. Left and right each select a fold-out or
headband element alongside the central pair, giving four simultaneous inputs.
The reported hand-cover test maps G3 mask bits 0/1 to the crossed pair and
2/3 to the left/right fold-outs in that switch state.
The [switching trial](https://github.com/tinkerglass-org/tinkerglass-mod-analog/pull/7)
samples one alternate side per field during vertical blanking and averages
the estimated combined benefit over roughly 250 ms. This is selection
across time. Do not transfer that switch map to N3. The [four-chain N3 report](third-party-sdr.md#four-chain-reception-and-field-timing)
covers active lanes in a modified configuration. The route table below
describes OpenDJI's measured configuration.

This is the complete map of the Sparrow2 receive chains exposed by the ODJI
analog stack.  It covers every capturable antenna combination, every demod
route that consumes it, the live N3 measurements, and what remains G3-only.

Live evidence: N3 `e3t_zv300` fw `01.00.0900` and G3 `e3t_zv902` fw
`01.00.1400` build `32055`, 2026-12-08.  The G3 runs include a real VTX on
**B8 / 5866 MHz**.

---

## 1. Hardware model

| Chain | Mask | N3 | G3 | Notes |
|---|---:|---|---|---|
| `RXDFE0` | `0x01` | idle | active | `RX0` |
| `RXDFE1` | `0x02` | idle | active | `RX1` |
| `RXDFE2` | `0x04` | active | active | `ANT2` |
| `RXDFE3` | `0x08` | active | active | `ANT3` |

The dump engine (`RXDFE_DUMP_CTRL`, `0x71202e64` on N3 / `0x71203634` on G3)
takes a 4-bit `ant_mask` at bits 16..19.  Its DMA ring writes **8 bytes per
sample pair**: word 0 = first selected chain `[I,Q]`, word 1 = second selected
chain `[I,Q]`.  A single selected chain lands in **word 0**; word 1 is not a
meaningful second chain in that capture.

Because the ring has exactly two 32-bit word lanes, the exhaustive set of
simultaneously capturable combinations is:

- **4 single chains** (`0x01`, `0x02`, `0x04`, `0x08`), and
- **6 two-chain pairs** (`0x03`, `0x05`, `0x06`, `0x09`, `0x0a`, `0x0c`).

The standard route parser accepts one or two chains. Raw captures can use
a different layout. See the [N3 lane audit and matched trials](n3-bench.md).
The tested N3 receive state yielded usable samples from lanes 2 and 3.
Modes that request RX0/RX1 fall back to the N3 AUTO pair.

**The format follows the chain count (measured 2026-12-13).** With one or two chains
selected the 8 bytes are that many 16-bit I/Q lanes; with three or four the same 8 bytes
are four 8-bit lanes (IQ8X4). On N3, `ant_mask 0x0c` gave dual IQ16 (bytes 1/3/5/7 are
exactly the sign extension of the byte before them, 100 % of samples) and `0x0f` gave
IQ8X4 with chains 0/1 exactly zero. So "word 0 = first chain, word 1 = second chain" above
is the 1–2-chain case only.

**The N3 has four antennas in hardware.** DJI's FCC antenna datasheet for `ZV300`
(exhibit 7755384) lists `Ant0`–`Ant3`, all 5.8 GHz and linear (`Ant0`/`Ant1` external omni
2.50 dBi, `Ant2`/`Ant3` internal 4.00 dBi); the product is **2T4R**. The `idle` column
describes the observed state. In earlier checks, all four RXDFE blocks answered with the
RFIC id `0xc4680000`, all four have programmed descriptor rings (`+0xa4`/`+0xac`), and only
`+0xb4` differs (`0,0,1,1`). The search found no single-bit enable in `0x5204xxxx` or the safe
`0x5200xxxx` windows; the lead is the G3 precedent — the O4 search *computes* a receiver
count and a four-byte call-site patch restores four chains, i.e. a code path in L1C, not a
register. Confirming it statically is blocked: the N3 `l1c.img` is an `IM*H` container with
a non-public generation key (all five public o-gs keys fail `plain_cksum`).
The physical antenna mapping and simultaneous availability of all four
inputs in N3 analog mode remain open. The previously reported pair
correlation of 0.685 alone
does not determine the SNR gain of a combiner.

---

## 2. Every antenna mode

`odji_ant_mode_t` has 23 entries.  `MIMO` captures both lanes, `DIV` measures
both and uses the stronger lane per frame, `COMBINE` phase-aligns the two lanes
by a 0/180 degree sign and averages them.

| # | Name | Mask | Role | Chains | N3 |
|---:|---|---:|---|---|---|
| 0 | `auto` | scan | single | strongest single chain | yes |
| 1 | `ant2` | `0x04` | single | ANT2 | yes |
| 2 | `ant3` | `0x08` | single | ANT3 | yes |
| 3 | `rx0` | `0x01` | single | RX0 | falls back |
| 4 | `rx1` | `0x02` | single | RX1 | falls back |
| 5 | `mimo` | `0x0c` | MIMO | ANT2+ANT3 | yes |
| 6 | `div` | `0x0c` | DIV | ANT2+ANT3 | yes |
| 7 | `mimo01` | `0x03` | MIMO | RX0+RX1 | falls back |
| 8 | `combine` | `0x0c` | COMBINE | ANT2+ANT3 | yes |
| 9 | `div01` | `0x03` | DIV | RX0+RX1 | falls back |
| 10 | `combine01` | `0x03` | COMBINE | RX0+RX1 | falls back |
| 11 | `mimo02` | `0x05` | MIMO | RX0+ANT2 | falls back |
| 12 | `div02` | `0x05` | DIV | RX0+ANT2 | falls back |
| 13 | `combine02` | `0x05` | COMBINE | RX0+ANT2 | falls back |
| 14 | `mimo03` | `0x09` | MIMO | RX0+ANT3 | falls back |
| 15 | `div03` | `0x09` | DIV | RX0+ANT3 | falls back |
| 16 | `combine03` | `0x09` | COMBINE | RX0+ANT3 | falls back |
| 17 | `mimo12` | `0x06` | MIMO | RX1+ANT2 | falls back |
| 18 | `div12` | `0x06` | DIV | RX1+ANT2 | falls back |
| 19 | `combine12` | `0x06` | COMBINE | RX1+ANT2 | falls back |
| 20 | `mimo13` | `0x0a` | MIMO | RX1+ANT3 | falls back |
| 21 | `div13` | `0x0a` | DIV | RX1+ANT3 | falls back |
| 22 | `combine13` | `0x0a` | COMBINE | RX1+ANT3 | falls back |

Aliases: `a`/`chain0`/`ant0` = `ant2`, `b`/`chain1`/`ant1` = `ant3`,
`diversity`/`sel` = `div`, `both`/`2x2`/`pair` = `mimo`, `mrc` = `combine`,
`mimo23`/`div23`/`combine23` = the `0x0c` modes, and `pair01`..`pair13` = the
matching MIMO pair.

Raw-mask syntax is accepted anywhere a mode name is accepted:

```text
0x05            -> mimo02 (single 0x04 -> ant2, 0x0c -> mimo)
mask:0x05       -> mimo02
div:0x05        -> div02
combine:0x0a    -> combine13
```

Only masks with one or two bits in `0x0f` are valid; `0x00`, `0x07`, `0x0f`
and anything above `0x0f` are rejected.

---

## 3. Route x antenna interaction

| Route | Single chain | MIMO pair | DIV pair | COMBINE pair | Capture output |
|---|---|---|---|---|---|
| `host16` | lane 0 demod | both lanes measured, lane 0 demod | both measured, stronger lane demod | sign-aligned sum demod | n/a |
| `host16raw` | lane 0 demod | same, continuous zero-copy stream | same | same | n/a |
| `host8` | lane 0 int8 stream | probe + lane 0 int8 stream | short pair probe, stronger lane int8 | short pair probe, stronger lane int8 (single-lane stream) | n/a |
| `ap8` | lane 0 on-AP FM-S8 | probe + lane 0 phase stream | short pair probe, stronger lane phase | short pair probe, stronger lane phase | n/a |
| `raw` | lane 0 saved | both lanes saved | both lanes saved | both lanes saved | `capture_<MHz>MHz.iq` |

`COMBINE` is only a true two-lane sum on `host16`/`host16raw`/`raw`; the
`host8` and `ap8` streams carry one lane, so they use the DIV selection instead.
`capture` now uses the currently selected `ant_mask` (previously hard-coded to
`0x0c`), so a raw capture records exactly the chosen combo.

Lane mapping for pairs is the ascending selected chain: the lowest set mask bit
goes to word 0, the highest to word 1.  For example `0x05` = RX0 in word 0 and
ANT2 in word 1; `0x0c` = ANT2 in word 0 and ANT3 in word 1.

---

## 4. Commands

```sh
# Host toggles (writes analog.cmd only)
./sdr/analog_ctl.sh antenna div13
./sdr/analog_ctl.sh antenna combine:0x05
./sdr/analog_ctl.sh scan            # AUTO single-chain probe
./sdr/analog_ctl.sh survey 5        # every single + every pair, prints CSV

# Direct daemon commands
echo 'set-antenna mimo02' >> /data/local/tmp/odji/analog.cmd
echo 'ant-survey'        >> /data/local/tmp/odji/analog.cmd
echo 'capture'           >> /data/local/tmp/odji/analog.cmd   # selected mask

# CLI without the daemon
/data/local/tmp/s2_usb3_ctl antsurvey 0a3b g3
/data/local/tmp/s2_usb3_ctl iq /data/local/tmp/odji/x.iq 0x4000 0x00103100 0x05
```

Every direct CLI path takes the mask/lane explicitly:

| Command | Antenna argument | Use |
|---|---|---|
| `iq` | `ant_mask` (5th arg) | one-shot int16 capture |
| `stream` | `ant | mask | word<<8` | int8 stream, lane in bit 8 |
| `streamraw` | `ant_hex` | continuous raw int16 stream |
| `demods8` | `ant_mask`, `word` | on-AP FM-S8 phase stream |
| `ant` | `nf_hex`, `n3/g3` | single-chain probe |
| `antsurvey` | `nf_hex`, `n3/g3` | every single + every pair |

`ant-survey` writes `/data/local/tmp/odji/ant-survey.csv`:

```text
# ODJI antenna survey freq=5805 target=n3
mask,kind,rms0,rms1,corr_permille,sign
0x0004,single,29,0,0,0
0x0008,single,1914,0,0,0
0x000c,pair,653,651,449,1
```

(`findings/sdr/antenna-survey-n3.csv` is this exact run.)  The retry loop is
what makes the `0x0008` row useful: a single 2 ms capture often lands in the
receiver's off window, while three attempts caught the strong chain.

Both the daemon and CLI surveys retry each short capture three times and keep
the strongest attempt, because the stock receiver is gated on a ~51 ms on /
~60 ms off duty cycle.  Statistics use the **last quarter** of the capture:
the first DMA beats can be ring priming, and a single-chain capture can leave
stale pair data in lane 1 in an early part of the buffer.

---

## 5. Live N3 results (2026-12-08)

### Route x antenna matrix

- [`analog-matrix-n3.csv`](analog-matrix-n3.csv): 24/24 cells
  `match=yes` (4 routes x 6 real N3 choices).
- [`analog-matrix-n3-ap8.csv`](analog-matrix-n3-ap8.csv): 6/6 AP8 cells
  `match=yes`; together with the 24 above, **30/30** across all five routes.
- [`analog-matrix-n3-full.csv`](analog-matrix-n3-full.csv): 23/23 cells
  `match=yes` (all named modes on `host16`; G3-only modes correctly fall back
  to `ant_mask=0x000c` on N3).

Every cell reports the requested `route`/`ant_mode`, the applied `ant_mask`,
`ant_word`, `signal_db`, `frames`, `hsync`, `cvbs`, the per-chain `ant_scan`
list and a `match` flag.  The matrix is the proof that the daemon applied the
requested path, even when the channel was quiet.

Representative rows:

```text
host16,ant2,...,0x0004,0,-67,33,100,0,...,yes
host16,div,...,0x000c,0,-67,100,...,yes
host8,div,...,0x000c,0,-69,100,1,...,yes
host16,mimo13,...,0x000c,0,-98,...,yes   # G3-only mode -> N3 fallback
```

### Raw lane mapping

Raw `capture_5805MHz.iq` files (983,040 bytes each) were pulled for each N3
mode and analysed over the last quarter:

| Mode | Mask | rms lane 0 | rms lane 1 | corr | Meaning |
|---|---|---:|---:|---:|---|
| `ant2` | `0x04` | 63.86 | 0.00 | — | single chain in word 0 |
| `ant3` | `0x08` | 3.57 | 0.00 | — | single chain in word 0 (no signal at this instant) |
| `mimo` | `0x0c` | 65.10 | 57.05 | -0.03 | both chains live |
| `div` | `0x0c` | 2.60 | 3.35 | +0.46 | both chains live |
| `combine` | `0x0c` | 2.93 | 3.28 | +0.24 | both chains live |
| `auto` | `0x08` | 3.86 | 0.00 | — | AUTO picked a single chain |
| `rx0` | `0x0c` | 3.02 | 3.64 | +0.35 | N3 fallback to the AUTO pair |

The source was intermittent during the run, so the absolute RMS changes
between captures; the lane layout and mask application are stable.  A strong
capture shows `ant2` with lane 0 only and `mimo` with both lanes, which is the
expected single vs pair packing.  The final daemon's `capture` command (which
now uses the selected mask) reproduced this: `ant2` -> lane 0 `2.72`,
lane 1 `0.00`; `mimo` -> lane 0 `3.05`, lane 1 `3.28`.

### Observations

- `DIV` and `COMBINE` frequently produced `hsync=100` / `cvbs=1` when `MIMO`
  (lane 0 only) was quiet, i.e. the useful signal was on lane 1.  This is the
  practical reason to try all three roles for a pair, not just `MIMO`.
- `AUTO` probes single chains only.  With an intermittent source it can pick
  the wrong chain for one cycle; `DIV`/`COMBINE` are more stable when both
  chains are available.
- On N3 every G3-only mode is accepted but resolves to `0x0c`; status still
  reports the requested mode so the fallback is visible in the matrix.

---

## 6. G3: the full 4-chain space (live, 2026-12-08)

G3 (`e3t_zv902`, fw `01.00.1400`, build `32055`) was brought up with the
G3 hook and the same daemon.  All four `RXDFE0..3` chains respond:

```text
mask=0x0001 rms=27   RX0
mask=0x0002 rms=29   RX1
mask=0x0004 rms=29   ANT2
mask=0x0008 rms=28   ANT3
```

### Full route x mode matrix

```sh
ODJI_TARGET=g3 ODJI_ROUTES="host16 host16raw host8 raw" \
  ODJI_FREQ=5785 ./sdr/analog_matrix.sh       # 92 cells
ODJI_TARGET=g3 ODJI_ROUTES=ap8 \
  ODJI_FREQ=5785 ./sdr/analog_matrix.sh       # 23 cells
```

Result: **115/115 cells `match=yes`** across all five routes and all 23 modes.

- [`analog-matrix-g3-full.csv`](analog-matrix-g3-full.csv): 92/92
  (`host16`/`host16raw`/`host8`/`raw` x 23 modes).
- [`analog-matrix-g3-ap8-full.csv`](analog-matrix-g3-ap8-full.csv): 23/23
  (`ap8` x 23 modes).

The matrix confirms that every requested `ant_mode`/`ant_mask`/`ant_role` is
applied, including the mixed pairs `0x05`/`0x06`/`0x09`/`0x0a` and all three
roles for each pair.

### G3 survey

```text
# ODJI antenna survey freq=5785 target=g3
mask,kind,rms0,rms1,corr_permille,sign
0x0001,single,35,0,0,0
0x0002,single,35,0,0,0
0x0004,single,925,0,0,0
0x0008,single,927,0,0,0
0x0003,pair,24,24,799,1
0x0005,pair,25,24,812,1
0x0009,pair,33,34,759,1
0x0006,pair,905,905,462,1
0x000a,pair,911,913,465,1
0x000c,pair,921,923,483,1
```

This run is [`antenna-survey-g3.csv`](antenna-survey-g3.csv); the raw repeats
are `antenna-survey-g3-run1.csv` … `run3.csv`.  The source at `5785 MHz` was a
broadband 5.8 GHz source (consistent with WiFi/interference), not a VTX: the
channel scan showed hits every ~40 MHz (`5725`, `5765`, `5785`, `5825`, `5845`,
…).  `ANT2`/`ANT3` received it strongly; `RX0`/`RX1` were usually at the noise
floor but could become active between runs.

### B8 VTX run (5866 MHz)

With a real VTX on **B8 (5866 MHz)**, the full 5-route x 23-mode matrix was
repeated:

- **115/115 `match=yes`** — [`analog-matrix-g3-b8-full.csv`](analog-matrix-g3-b8-full.csv)
  (23 cells per route: `host16`, `host16raw`, `host8`, `raw`, `ap8`).
- Decoded video (`hsync=100` / `cvbs=1`) per route:
  - `host16`: 15 / 6 of 23
  - `host16raw`: 6 / 2 of 23
  - `host8`: **23 / 23**
  - `ap8`: 23 / 17 of 23
  - `raw`: 0 / 0 (capture-only, expected)
- The VTX is strong enough to saturate the short survey captures.  Single-chain
  values can jump to ~15000 while a long raw capture of the same chain is
  ~480.  The matrix is still the authoritative path test; treat the survey as a
  relative indicator, not a calibrated power meter.  A longer capture or a
  per-chain gain control is the next measurement fix.

Live app checks on B8:

- `apps/ant-compass` (pair `0x0c`): `phase=-62.7 deg`, `bearing=-20.2 deg`,
  `coherence=0.725`, `rms0=1564`, `rms1=692` —
  [`ant-compass-g3-b8.txt`](ant-compass-g3-b8.txt).
- `apps/blackbox-viewer` (pair `0x0c`): one 983,040-byte snapshot,
  `rms0=1571`, `rms1=699` — [`blackbox-g3-b8.txt`](blackbox-g3-b8.txt).
- `apps/rf-motion`: live score reacts to the VTX/AGC changes (the metric is
  intentionally sensitive; see [`rf-motion-g3-b8.txt`](rf-motion-g3-b8.txt)).
- `apps/ant-heatmap`: live 4-chain + 6-pair view saved as
  [`ant-heatmap-g3-b8-live.txt`](ant-heatmap-g3-b8-live.txt).

### G3 observations and caveats

- **All four chains and all six pairs are real.**  The matrix proves the mask
  and role selection; the survey shows live per-lane data for every pair.
- **Lane values are AGC/source dependent.**  With a broadband WiFi source the
  same pair can show one or both lanes hot between runs.  A stable CW/VTX on a
  single channel is the right calibration source for exact lane/phase mapping.
- **G3 pair captures can transiently re-enumerate the USB device.**  The
  daemon recovers and keeps running, but `adb` may drop for a few seconds.  The
  matrix script now waits up to `ODJI_ADB_WAIT` (default 30 s) and retries each
  `adb shell` call, which is why the 115-cell run completes.
- **G3 uses a smaller analog snapshot** (`0x000f0000`, ~983 KiB) than N3
  (`0x001e0000`, ~1.9 MiB) to avoid lapping the DMA ring before USB drains it.
- **`analog.cmd` startup replay fixed.**  The daemon now reads the command file
  to EOF when initialising `cmd_pos`, so a long history from earlier sessions
  is not replayed on the next start.
- **Survey warm-up.**  The first capture after a mask change is discarded (or
  used only as a fallback), and the next attempts are retried; this removes the
  AGC/RFIC transient that made early G3 surveys look like a strong signal on
  every chain.

The live 4-chain heatmap is saved as [`ant-heatmap-g3.txt`](ant-heatmap-g3.txt).

---

## 7. Limitations and safety

- **Two chains per capture.**  The DMA has two word lanes.  A 3- or 4-chain
  "view" must be assembled from sequential captures; the code rejects such
  masks rather than silently dropping chains.
- **Single-chain lane 1 is not meaningful.**  It can contain stale pair data.
  The scan/survey use lane 0 only for single masks and the last quarter of the
  buffer for statistics.
- **COMBINE is equal-gain 0/180 degree alignment**, not calibrated per-sample
  MRC.  It assumes the chains share the LO and differ only by sign.
- **Polarization.**  The integrated goggle antennas are **linear**, not
  circular.  A linear VTX aligned with them loses nothing; a circular VTX
  (either handedness) gives up about 3 dB, and a linear VTX turned 90° is a
  deep null.  Software diversity cannot recover a cross-polarized analog VTX;
  fix the VTX antenna first.
- **AP8 is experimental.**  Repeated AP8 runs can leave the volatile hook
  endpoint unresponsive.  A daemon stop can do the same, as can a long burst
  of back-to-back captures (a direct `antsurvey g3` on N3 reset the endpoint
  after two captures).  Re-run `./sdr/s2_ap_bringup.py` (or
  `./sdr/odji_analog_start.sh --stop` followed by a fresh start) to recover;
  no persistent change is made.
- **Mixed pairs are G3-only.**  N3 has RX0/RX1 idle, so `0x05`/`0x06`/`0x09`/
  `0x0a` cannot be validated there; the daemon falls back to `0x0c`.  They are
  live-verified on G3 (`115/115` matrix cells) and host-tested for N3 fallback.
- **N3 G3-only modes are fallbacks, not real chain changes.**  `rx0`, `rx1`,
  `mimo01`, `mimo02`, `mimo03`, `mimo12`, `mimo13` and their DIV/COMBINE forms
  all resolve to `ant_mask=0x000c` on N3; the status `ant_mode` still reports
  the requested name, so the fallback is visible.

---

## 8. Host verification

`./sdr/build.sh` runs the exhaustive host test:

```text
analog_routes host test: ALL PASS (23 modes, 6 G3 pairs)
```

It checks every mode name, raw-mask parsing, G3/N3 mask resolution, pair
enumeration, every single and every pair x role round-trip, lane low/high
extraction, DIV selection, COMBINE sign alignment and the shared pair
statistics used by the survey.
