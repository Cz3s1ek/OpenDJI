# Custom SDR firmware on Sparrow2: what it would unlock, what it would not

**Question this answers:** if we ran our own firmware on the Sparrow2 radio (the way
Twotoz's prototype points at), what could we actually gain — and how much of that is
reachable without it?

**Status:** analysis. Every hardware fact below is from our own RE
(`sparrow2-architecture.md`, `sparrow2-container-encryption.md`,
`sparrow2-maskrom-analysis/`, `analog-receive-cycle.md`, `analog-cpu-re.md`) plus the
measurements in `analog-intake-chroma-snr.md` §11–§16. Nothing here has been run as a
persistent image.

---

## 1. What "custom firmware" can mean here — three levels

| Level | What it is | Blocker | We have |
|---|---|---|---|
| **L1 — RAM hook** | Our `s2_ap_hook.c` loaded into AP ITCM via LK, called from `omc_init`, lost on power cycle | none (volatile by design) | **shipping today** |
| **L2 — persistent AP patch** | The same code, or a modified stock AP, written into the `ap` partition | container re-encryption (solved, §2) + a full AP image that still brings up the SoC | feasible, not attempted |
| **L3 — own SDR stack** | Replace the RXDFE/DSP/L1C path with our own firmware | S2 DSP execution remains unproven and L1C controls RF calibration | out of reach today |

The gap between L1 and L2 is **persistence and boot ordering**, not capability: at L1 we
already execute arbitrary code on the M7 that owns the dump engine.

## 2. The container does not stop us

`ap.img` is a TBIE `IM*H` container: AES-128-CTR payload, content key unwrapped from a
fourcc-keyed efuse/OTP key, and verification by the container's own `plain_cksum` +
SHA-256 digest (`sparrow2-container-encryption.md` §1, §5). There is **no asymmetric
signature** in the verify path — the LK routine at `0x6110ada8` checks length, checksum
and digest only, and the LK also carries a fallback key blob that is *not* efuse-overwritten.

That is exactly why our bring-up can already make `flash:modem-sparrow-ap` decrypt
`ap.img` into RAM and hand it to the AP. A modified payload re-encrypted with the same
content key and a recomputed checksum/digest would verify the same way.

So the real cost of L2 is not the crypto — it is that `ap.img` is a BLLK blob that must
still initialise DDR, clocks, the RFIC and the USB PHY. A from-scratch AP image is a
multi-month project; a **patched stock image** is not.

## 3. What L2 would buy (and the size of each win)

Ranked by expected performance value, using the measured budget from §15–§16:

| # | Gain | Why it needs L2 | Expected |
|---|---|---|---|
| 1 | **A USB gadget we control** | The 25 MB/s ceiling is the stock CherryUSB/DWC3 sync bulk path, not the 5 Gbps PHY. Our own gadget could use many in-flight URBs / streams. | duty 6.7 % → 25–50 %; the only route to 25 fields/s at `bw=4` |
| 2 | **Boot-time DFE/dump configuration** | Start the dump engine before the stock stack arms it, with our own window and antenna mask, no bring-up race | removes the bring-up/wedge class of failures (`bw=3`, daemon kill) |
| 3 | **Direct display plane push** | Call `duss_hal_display_aquire_plane` + `dfb_alloc_buffer` from firmware | removes the 921 KB canvas file and the blit (§10) |
| 4 | **Field-aligned capture in firmware** | Arm the DMA on a V-sync edge detected in the AP, not in the host | every 4 ms window becomes usable (§16, option 1) |

## 4. What L2 would *not* buy

- **Realtime demodulation.** The M7's uncached read path caps at ~5 MSPS even with the
  arithmetic stubbed out (§15.1). Custom firmware does not make the M7 faster.
- **The S2 DSP.** The stock stack uses it for the OcuSync PHY. The
  [CEVA-X reference](../dsp/README.md) documents the ISA and offline tools.
  Running a custom demodulator and sustaining 15.36 MSPS remain open questions.
- **RF calibration.** L1C owns the per-channel calibration tables; replacing them is a
  separate RE project with real risk of regulatory non-compliance.

## 5. What is reachable **without** custom firmware

These are testable with the current hook and should be tried before any L2 work:

1. **Dump-engine cfg/decimation RE.** We only know `cfg = 0x00103100` (post-filter) and
   `0x00123100` (raw ADC). If the cfg word has a decimation or active-window field, the
   data rate drops at the source — the cheapest possible 2–8x duty win. A bit sweep that
   measures bytes/ms and decode quality would settle it in one bench session.
2. **Field-aligned capture in the hook** (option 1 of §16): the AP already sees the phase
   stream; a V-sync detector there can arm the dump at the right moment.
3. **Gap-tolerant flywheel** (option 2 of §16, in progress): keep the row across the 56 ms
   gap using the measured line period. Pure host code.

## 6. Twotoz: what is public, what we can contribute

Public: `C5VRX` (ESP32-C5 analog VRX, GPL-3.0 — a separate radio, clean-room input only)
and `GxVRX` (browser WebUSB root-ADB for Goggles 2). His `Findings_v0.1` prototype is the
part we have seen; we verified it against our own G3 `1400` / N3 `0900` trees and corrected
ten claims (`analysis/twotoz-findings-v01-verify-2026-12-07.md`, archive), including the
`/dev/dji_display` ioctl table (`0xc42044XX`, 51 commands) and `VIDEO_IN` (`0xc1b049XX`).

What we can hand him that he does not have publicly:

- the Sparrow2 dump-engine map (SHARERAM `0x731d8000`, `+0x20/+0x24/+0x28/+0x2c/+0x30/+0x38/+0x5c`),
- the TBIE container format and the fact that the verify path has no asymmetric signature,
- the LK/ITCM hook method (volatile bring-up in ~40 s, fully reversible),
- the L1C slot scheduler (507 ms) and the RF/AGC re-acquisition path,
- our G3/N3 surface map, which complements his Goggles 2 work.

The natural joint bench is his `triversity`/`OpenPocketTX` transmitter against our RX
stack: we have the demodulator and the measurement harness, he has the TX and the
diversity hardware.

## 7. Recommendation

1. **Do not start L2 for performance.** The only large win it offers (a custom USB gadget)
   is a multi-month M7 USB3 project, and the same duty gain may be reachable by finding a
   decimation field in the dump engine.
2. **Sweep the dump-engine cfg word first** — one bench session, potentially 2–8x.
3. **Finish the host-side work** (gap-tolerant flywheel, field-aligned capture in the hook),
   which needs no firmware change at all.
4. **Share the Sparrow2 map with Twotoz** and compare notes on the USB path; if his
   prototype already has a faster gadget, that changes the ranking in §3.
