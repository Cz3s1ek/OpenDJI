# Sparrow2 Analog Receive Cycle, Capture Stall & Gain Table

[Jump to radio gain measurements](#radio-gain-measurements)

**G3 follow-up, 15 December.** The contributor's [POC 1.4 trial](https://github.com/LAP87/OpenDJI/pull/78)
on build 38460 increased the number of synchronized observations from
43/300 to 290/300 and completed fields from about 1.7/s to 4/s. The
operator reported no visible gain. The receive cycle grew from roughly
343 to 514 ms. This result is specific to that test. There is no basis
for enabling that scheduler experiment on N3.

**Status: ✅ cycle, 3-way phase split, search-hold, gain/DC tables, and `wm1695` comparison reproduced on OpenDJI hardware (`za530_pro` & `wm1695`, fw `01.00.1600`); capture stall remains external-reported / un-reproduced in short runs.**

The ~`507 ms` receive cycle was initially measured at ~`10 Hz` on Goggles 3 (`e3t_zv902`, fw `01.00.1400` / build `32055`) via `gate-scan`, and has now been resolved at ~`200 Hz` on Goggles 3 (`e3t_zv902`, fw `01.00.1600` / build `38460`) for both `za530_pro` and `wm1695` image sets, alongside live verification of O4 search-hold and per-band gain/DC table writes on `za530_pro`.

What it changes for us: the analog receive path is not limited by the decoder alone. The stock
radio firmware gates the receiver on its own schedule, and the I/Q capture path can stall
after a few minutes. Both are upstream of `fm_cvbs_demod.c`, so decoder work cannot remove
them directly without radio-side hold control.

---

## 1. The receive cycle ("dead third")

### Measured on OpenDJI hardware (2026-12-08)

| Item | Value |
|---|---|
| Unit | Goggles 3 `e3t_zv902`, fw `01.00.1400` (build `32055`) |
| Method | `gate-scan`, sampled once per capture window (~`10 Hz`), `300` samples / `32 s` |
| Registers | RXDFE `+0x18` for all four chains (`0x52041018` / `0x52042018` / `0x52043018` / `0x52044018`) and `+0x1c` for the active chain |
| Period, `5785 MHz` | median `511 ms` (individual `404–650 ms`) |
| Period, `5866 MHz` | median `519 ms` |
| Duty | `~0.33` of samples in the strong phase at both frequencies |
| Chain lockstep | all four chains in the same phase on `298/300` samples |
| DMA pointer | never `0` in `32 s` (no stall during the run) |

So the cycle is real, firmware-driven and signal-independent on our unit: it shows up at
two unrelated frequencies with the same period and the same one-third duty. At `~10 Hz`
sampling the three phases cannot be separated cleanly; the `dead / weak / strong` split
below is still the external report's, and a faster sampler is needed to confirm it here.

Measured at ~`200 Hz` (`~5 ms/sample`, `300` samples / `1509 ms`) on `e3t_zv902` (`01.00.1600` / build `38460`, `za530_pro`) tuned to `5806 MHz` (`bw=4`, `0x0a3b`) plus `25×` `scan 0a3b`:

| Phase | Duration | `0x52041018` / `0x5204101c` | `scan 0a3b` `rms2` / `rms3` | Share |
|---|---|---|---|---|
| Strong | `168–171 ms` | `~18k–45k` (med `~20.4k–22.1k`) / `~14k–47k` | `87.36–102.12` / `105.20–113.00` | `105/300` (`35.0%`), `8/25` scans |
| Low A | `~166 ms` | `~252–479` (med `263–449`) / `~42–276` | `2.68–4.44` / `3.08–3.44` | ~`1/3` |
| Low B | `~165 ms` | `~137–582` / `~206–285` | `5.72–7.08` / `3.92–4.32` | ~`1/3` |

- **Cycle period**: rising edges on `0x52041018` at `263`, `773`, `1277 ms` (`510 ms` / `504 ms`, nominal `~507 ms`).
- **Four-chain lockstep**: in an `80`-sample multi-register trace (`3244 ms`), all four RXDFE chains (`0x52041018`..`0x52044018`) drop in lockstep every cycle.
- **`za530_pro` L1C2 root cause** (`0x73018000..0x73060000`, verified identical on `32055` and `38460`):
  - Switch table at `0x7302a688..0x7302a692`: Case 4 (`0x7302a690: e146` → `0x7302a920` slot switch) and Case 5 (`0x7302a692: e027` → `0x7302a6e4` active search).
  - Case 5 (`0x7302a6fc..0x7302a79a`) computes `(([r4+4] / 10) % 48) >> 4`, stepping `0 → 1 → 2` every `160` ticks (`480` ticks `≈ 507 ms`). On phase transition (`0x7302a89e..0x7302a8b4`) L1C2 writes `#0xae` (close RX window) and re-arms search with the next AGC step; when unchanged (`0x7302a8ca`) it writes `#0xad`/`#0xb0` (keep RX window open).
  - Additionally, `0x7302f8a8` (`fe1ff7fb` → `bl 0x7302b4ea`) clamps `[r4+0xa9]` to `2` RX chains whenever `mode == 5 && ant_cnt > 2`.
- **`wm1695` (`38460`) baseline & L1C2 static dump** (resolves lead #5 below):
  - Baseline `200 Hz` trace (`300` samples / `1595 ms`, `5806 MHz`, `bw=4`): strong windows last `176–186 ms` (`r1018` up to `13095`), rising-edge intervals `493 / 528 / 543 ms`, duty `90/300` (`30.0%`, `9/25` `scan` strong). This directly accounts for the `~525 ms` vs `~507 ms` difference reported between image sets.
  - Dumped the live `wm1695` L1C2 overlay (`0x73190000`, `256 KiB`). Static disassembly finds the analogous `tbb` search state machine at `0x731a13bc` / Case 2 `0x731a1522` (`([r4+4]/10 % 48) >> 4`, opening at `0x731a15f6` vs closing `#0xbb` at `0x731a1580`). Not live-patched yet (`wm1695` leaves `0x7302a690`/`0x7302f8a8` at `0x00000000`).

### Legacy/external reference (fw `01.00.1600`, prior report)

| Observation | Reported value |
|---|---|
| Cycle period | `507 ms`, steady |
| Structure | three parts of about `169 ms` each: dead / weak / strong |
| Gain-state byte | steps `0x0a → 0x2b → 0xec` |
| Dead phase | RX power registers `0x52041018` / `0x5204101c` drop about `10,000x` |
| True dead time | `105–145 ms` per cycle; the rest of the `0xec` phase still gives pictures |
| Unchanged across the cycle | channel, antenna, gain-record and RXDFE config words |

Measured on that unit with a receiver-state scan across the cycle (`4000` samples). The
cycle keeps running with the custom daemon stopped, so it is not driven by the daemon.


### Ruled out (on that unit)

- **Goggles transmitting.** The public FCC SAR filing shows only two `0.5 ms` TX bursts per
  `10.13 ms` frame, not a `169 ms` blanking window.
- **Antenna switching.** All four receive chains go dead together; the thirds are not an
  antenna rotation.
- **Gain table.** Holding the gain record on one step did not change pictures/s.
- **Request skipping.** Skipping capture requests inside the dead phase cost about `23 %`;
  live time per cycle is fixed.
- **Retune / scan-slot flag.** Retune pokes and a scan-slot flag flip changed nothing.
- **Bring-up code.** A NOP and an early return in the bring-up path were tried; the early
  return killed the radio until a normal bring-up restored it.

### Leads not yet tried

1. Check whether the cycle edges are whole multiples of the `5.634 ms` or `10.13 ms` frame
   (offline, from logs).
2. A line-addressed frame store that keeps the last good line per row through the dead phase.
3. A link-context gain lock with RMS feedback at byte `+0x11` of the link block.
4. Wideband capture during `0xec` with a carrier on: did the LO move, or is the input muted?
5. Compare bring-up image sets with a group whose cycle is `525 ms`.
6. Find the `507 ms` timer in a radio code dump from your own goggles, then patch it at
   bring-up and re-run the scan (success = the cycle disappears).

## 2. Capture stall

| Observation | Reported value |
|---|---|
| Onset | after `106–249 s` of capturing (one run stayed clean for `446 s`) |
| Signature | RX-dump DMA write pointer `0x5002005c` drops to `0` and stays there |
| Other registers | unchanged; the radio still answers commands |
| First change | lands at the first capture after an empty window in the dead phase |
| Recovery | full bring-up only (about `45 s`) |

Tried without success: re-arming the DMA, re-tune, bandwidth change, `CMD_RESTORE_DIGITAL`
from inside the daemon (`0` recoveries in `594 s`), resending settings, daemon-only restart
(loses the AP hook). Ruled out: USB hang, read flooding, the extra re-arm flag.

Untried: run the full radio restart on the goggles themselves when the pointer reads `0`
(no host round trip); find what feeds the DMA rather than the pointer; let the hook report a
DMA-start timeout as an error; avoid requesting a capture right after an empty window in the
dead phase.

## 3. Gain table location

| Item | Reported value |
|---|---|
| Table base | `0x71216180` |
| Record size | `0x38` bytes |
| Records | `88` |
| Gain byte | `+0x27` within a record |
| Writer | not found in the first radio program chunk; second chunk unread |

This is consistent with the static gain-table surface already recorded in
[`sparrow2-g3-live-surface-scan.md`](sparrow2-g3-live-surface-scan.md).

**Writer, usable layout, and OpenDJI live verification (`38460` `za530_pro`).** Rather than editing the 88-record `0x71216180` table, manual gain control writes the five per-band
gain-control tables that the O4 search reads when it opens a receive window, and keeps the
window with the search hold:

| Item | Value |
|---|---|
| Gain-control tables (`za530_pro`) | `0x71277468`, `0x712775a4`, `0x712776e0`, `0x7127781c`, `0x71277958` |
| Word `a` (stock, verified all 5) | `0x0aec1900` (`g0` at byte `+2`, `g1` at byte `+3`) |
| Word `b` (stock, verified) | `0x06121e2d` (`g2` at byte `+0`; 4th table `0x7127781c + 4` = `0x06121e28`) |
| DC-correction words (`za530_pro`) | `0x7120ebd4`..`0x7120ec98` (`8×` stride `0x1c`, all stock `0x01000100`) |
| DC stock / slow | `0x01000100` → `0x00000100` (slow tracking only; the quick estimate takes 14–55 % of the signal) |
| Search-hold words (`za530_pro`) | `0x7302a690`: `0xe027e146` → `0xe11ae11b`; `0x7302f8a8`: `0xfe1ff7fb` → `0xbf004608` |

Live gain & DC sweep on held `za530_pro` (`38460`, `5806 MHz`, release + `250 ms` reopen between steps):
- `G = 0x14` (`20 dB`): `0x52041018` median `823` (`761..898`), `scan rms2` median `14.98` (`10/10`).
- `G = 0x2c` (`44 dB`): `0x52041018` median `20,852` (`14048..26148`), `scan rms2` median `92.48` (`10/10`).
- `G = 0x2c` + slow DC (`0x00000100` on all 8 words): `0x52041018` median `20,883`, `scan rms2` median `90.96` (`10/10`).
- Note: on `wm1695` (`38460`), `0x71277468..958` and `0x7120ebd4..c98` read `0` / unrelated data (`0x712775a4` = `0x00000001 0x4805900c`), so both search-hold and gain commands verify the stock words before writing.

(Source note from Tinkerglass analog mod PR #84 / `mods/analog/view/gain.h`: a gain change briefly drops `6–30 ms` of picture on reopen, so closed-loop gain control in that mod gates updates with a `150 ms` damage window and `1.5×` upward hysteresis.)

## 4. Antenna behaviour during the dead phase & under search-hold

Baseline vs `search-hold` (`0x7302a690 = 0xe11ae11b` + `0x7302f8a8 = 0xbf004608`) on `za530_pro` (`38460`, `5806 MHz`):

- **Fast trace (`300` samples, `1495 ms`):** `105/300` (`35.0%`) strong before hold → **`300/300` (`100.0%`)** strong (`0x52041018` `16,530..54,467`, median `22,502`).
- **`scan 0a3b` (`25` samples):** `8/25` strong before (`rms2` `2.68..102.12`) → **`25/25` strong** (`rms2` `84.88..271.12`, `rms3` `103.04..244.76`).
- **`ant 0 g3` single-chain probe:** `37..40` RMS in dead phase before → **`1478..1559`** across all 4 chains (`0x01`, `0x02`, `0x04`, `0x08`).
- **`antsurvey 0 g3` 2-chain pairs:** pairs `0x03`/`0x05`/`0x09`/`0x06` (`ANT0`/`ANT1`) were clamped (`24..26` RMS) before unlocking `0x7302f8a8` → **`1520..2039` RMS** across all 6 pairs (`80/80` samples locked high across all 4 RXDFE chains in `multi` trace).
- **Clean release:** restoring stock `0x7302a690`, `0x7302f8a8`, gain tables, and DC words plus `CMD_RESTORE_DIGITAL` immediately resumed O4 digital hopping (`0x71248f7c` hopped between `0x0a00` and `0x0856`).

OpenDJI has all 23 capturable modes mapped in [`antenna-paths-and-combos.md`](antenna-paths-and-combos.md).

---

## 5. Static RE: the L1C2 slot scheduler (the 507 ms origin)

The cycle is **not a timer constant**. It is a frame-counted state machine in the
L1C2 overlay (`0x73018000`), in the per-slot receive-window scheduler. Addresses
below are load addresses; file offset = address − `0x73018000`.

| Address | File offset | Role |
|---|---|---|
| `0x73027eac` | `0xfeac` | slot dispatcher, invoked by function pointer (no `bl` in the image) |
| `0x73029b22` | `0x11b22` | per-slot worker, called once from `0x73027f12` |
| `0x2004c388` | — | slot context table, stride `0xa0`, five slots (`idx*5*32`) |

Counters at `0x7302a2aa`–`0x7302a2c4`:

```
7302a2b2  cbz r0,->skip          ; enable flag
7302a2b4  ldrh r0,[r4,#24]       ; c0 = slot->f18
7302a2b6  adds r0,#1
7302a2bc  cmp  r0,#10            ; c0 >= 10 -> re-arm the receive window
7302a2c0  ldrh r0,[r4,#26]       ; c1 = slot->f1a
7302a2c2  cmp  r0,#50            ; c1 >= 50 -> the 507 ms branch
```

- **50 × 10.13 ms = 506.5 ms** → the external 507 ms (our live `511/519 ms` is
  within unit/clock tolerance).
- **10 × 10.13 ms = 101.3 ms** → the `~110 ms` O4 idle-scan gate already measured
  in [`rxdfe-and-iq-streaming.md`](rxdfe-and-iq-streaming.md) §4.
- The `c1 >= 50` branch reads a hardware status halfword at `0x2000006e`
  (`ldrh r0,[r8]`), extracts bits 8..11 (`ubfx r0,r0,#8,#4`) and only re-arms if
  that field `!= 4`.
- The three ~169 ms dead/weak/strong phases are **not** explained by this code;
  they are an RFE/AGC re-acquisition consequence (`0x52041800 + 0x1000·n`,
  configured by `0x73018da0`), not a separate timer.

**Confidence: medium-high (0.6–0.7).** The unverified premise is that the worker
runs once per air frame (10.13 ms); if it runs per 1 ms sub-slot, the same code
means 10 ms / 50 ms.

### Stage 0 probe (no patch)

> **Resolution note (live G3 `01.00.1600`, `za530_pro`):** `slot-watch` requires AP-bus L1C DTCM addresses (`0x7124c3a0`, `0x7120006c`, `0x712070a0`, fixed from AP-local `0x200xxxxx`), and the 3-phase `~507 ms` cycle was subsequently resolved live via the Case 5 `0x7302a688..92` switch table in §1 and §4 (see live hold results above).

`slot-watch [n]` in `analog.cmd` samples, once per analog loop:

| Field | Address |
|---|---|
| slot 0 `f18` (u16) | `0x2004c3a0` low half |
| slot 0 `f1a` (u16) | `0x2004c3a0` high half |
| status halfword | `0x2000006e` (read `0x2000006c`, high half) |
| mode byte | `0x200070a0` |

Expected if the hypothesis is right: `f18` ramps 0→9 and wraps at **~101 ms**,
`f1a` ramps 0→49 and wraps at **~506 ms**, both 1:1 with the `gate-scan` phase
edges. If `f18` wraps at ~10 ms, the cadence is 1 ms and the patch candidates are
wrong — stop.

### Patch candidates (L1C2, LK/bring-up only)

| # | Site | Change | Effect if right |
|---|---|---|---|
| P1 | `0x7302a2c2` `cmp r0,#50` (file `0x122c2`) | `0x32` → `0x02` | outer period collapses to ~20 ms |
| P2 | `0x7302a2bc` `cmp r0,#10` (file `0x122bc`) | `0x0a` → `0x01` | 101 ms re-arm becomes every frame |
| P3 | `0x7302a2b2` `cbz r0` (file `0x122b2`) | NOP the counter block | no periodic re-arm at all |

Risks: `c1` is saturating and never reset in this branch, so P1 makes the
force-re-arm path permanent and the state machine may never return to idle
(`RESTORE_DIGITAL`/stock scan could stop working until reboot). Patch L1C2 at
LK/bring-up, not runtime; test analog-only with the stock agent stopped; one word
per test; a full bring-up (~45 s) restores stock.

---

## What OpenDJI does about it

- **Optical / baseband resilience:** `fm_cvbs_demod.c` stages lines before a window's first V-sync so brief capture gaps do not corrupt rows (`fm_cvbs_reset_line()`, see [`analog-fm-cvbs-and-ui.md`](analog-fm-cvbs-and-ui.md)).
- **Diagnostic sampling (`gate-scan` & `slot-watch`):** `gate-scan [n]` samples `0x52041018`..`0x52044018` + `0x5002005c` DMA pointer. `slot-watch` now reads the AP-bus L1C DTCM addresses (`0x7124c3a0`, `0x7120006c`, `0x712070a0`, fixed from AP-local `0x200xxxxx`).
- **Stall watchdog:** watches `0x5002005c` every ~`0.5 s`, triggers one `CMD_RESTORE_DIGITAL` + re-tune recovery attempt before publishing `stall=1`.
- **Guarded G3 `za530_pro` `CMD_SEARCH_HOLD` & `CMD_SET_GAIN` (opt-in):**
  - `s2_ap_hook.c` exposes `CMD_SEARCH_HOLD` (`17`) and `CMD_SET_GAIN` (`18`), validating exact stock/patched `0x7302a690` / `0x7302f8a8` and `0x71277468..958` / `0x7120ebd4..c98` signatures (`ODJI_ERR_UNSUPPORTED_LAYOUT = 0xe0000005` on N3 `fw 0900` and G3 `wm1695` so non-matching images are never written).
  - `tune_5g_sync()` and `restore_digital_stock()` automatically release/re-hold cleanly so tuning and returning to digital mode stay glitch-free.
  - Exposed in `s2_usb3_ctl` (`hold [on|off|status]`, `gain <db|stock> [slowdc|stockdc]`) and opt-in daemon commands (`set-hold <0|1>`, `set-gain <db|0> [0|1]`, default OFF).
- The capture stall remains open and is not addressable from `fm_cvbs_demod.c`.

## Radio gain measurements

### Fast gain: the radio chips' own gain registers

The analog mode so far changed gain the way DJI does: pick a band in the gain
table, force the search into its held state, let the L1 core open a new receive
window with the new value. That costs a picture — three video lines, about
200 µs — and at 10 MHz with four receivers it eventually trips an assert in the
L1 core and restarts the radio (observed after 256, 467, 995 and 1598 changes in
a stress run).

A change written straight into a radio chip's gain register is in the samples
within two frames instead (0.26 ms per frame with four antennas, 0.53 ms with
fewer), and costs no picture at all. 12 600 such writes ran back to back on the
bench without a restart.

#### Where the value lives

Each radio chip hangs on a serial bus that the L1 core programs when it opens a
receive window. Inside the window, every input has a gain register of its own.
With input `i`:

```c
RF_BUS(i)      = 0x52008800 + 0x800 * (i >> 1)
RF_GAIN_REG(i) = (i & 1) ? 0x2d00 : 0x2500
L1C_GAIN_WORD(i)  = 0x7126c028 + 4 * i   /* what the L1 core last set */
L1C_GAIN_TABLE    = 0x7126c0e0            /* the per-band table behind it */
```

The offset is `0x2500` on the even input of a chip and `0x2d00` on the odd one.

`L1C_GAIN_WORD` mirrors the value in bits 17–24 (the antenna's gain byte),
7–12 (the step asked for) and 6 (external amplifier). Reading it back is how a
writer can tell whether the core has moved the gain behind its back.

#### Why it is safe

While the search is held, no window opens, and nothing else on either bus
writes. The hook therefore writes only in that state and only when the L1 core is
not talking — the buses are shared with it. The external amplifier is left
alone: switching it needs a new receive window, which is exactly the cost this
change removes.

If a window cannot be prepared, or a chip does not answer, the hook leaves the
gain alone and the stock path takes over within half a second.

#### The loop

Per frame, from the peak of the samples:

| condition | action |
| --- | --- |
| peak ≥ 1536 on the 16-bit scale, or ≥ 4 of the looked-at components at that level | 12 dB down at once |
| peak ≥ 1408 for 2 ms | one step (2 dB) down |
| peak ≤ 896 for 16 ms, then every 2 ms | one step up |
| peak ≤ 224 | two steps at once |

One gain is used for all four inputs: combining them and picking the best make
their noise equal. A component that clips is not chosen by the antenna logic, so
the peak used for the decision is floored at `FG_HIGH` for such a component,
otherwise the gain would stay where a weak input needs it and a strong one would
stay shut out.

#### Relation to the table path

Changing the DJI gain table alone (`0x7126c0e0`, five per-band entries) changes
which values are used, not how fast they arrive: the cost is the new receive
window plus the wait for the core, not the table lookup. The two are
complementary — the table sets the band's starting point, the register write
moves from it.

The addresses used by the current auto-gain in this repository
(`0x71277468`, five entries, stride `0x13c`) belong to a different structure and
are written through the held-state path; they are not the per-input gain words
above.

#### Open questions

- N3 carries the same `za530_pro` radio stack, so the register layout is
  expected to match while the L1C-side addresses (the `0x7126xxxx` words and the
  hold words) move with the image. A port needs the N3 equivalents found before
  anything is written. The N3 L1C image does carry a register block of the same
  shape — pairs at `+0`/`+4`, spaced `0x800` (`0x52000c10/14`,
  `0x52001410/14`, `0x52001c10/14`, `0x52002410/14`, `0x52002c10/14`) — but not
  the bus base or offsets this change uses, so the mapping has to be redone per
  image rather than copied.
- G2/`zv900` uses an older radio with a different register map; nothing of this
  is expected to carry over without locating its own gain register first.
- The two-sample figure was measured on the bench with one transmitter. Flight
  behaviour, weak signals with other transmitters on the air, and an O4 link
  after it are untested as of 2026-12-12.
