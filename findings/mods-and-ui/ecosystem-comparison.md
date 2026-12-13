# Ecosystem Comparison: Open Tools for Goggles 3 / N3

What the public open-source projects provide, verified against their source and against
live checks on both goggles.

---

## Open-source projects

| Project | Target | License | What It Provides |
|---|---|---|---|
| **E420Z** (`DJI-GOGGLE-N3-ADB-ROOT-SHELL-APP`) | Goggles N3 (`fw 0900`) | MIT + AGPL | `dji_blackbox` `19/31` RCE → ADB root, `sys_perf` hook chain, OMX `vc8000d -> extra_blending` PC video-in (`5572`), `libew_gls` menu slot map, `dmabuf` overlay SDK. |
| **toolya** (`grom-labs/toolya`) | Goggles 3 (`ZV902`) | AGPL-3.0 | Single-frame DUML session ADB-root enable (`0x1b`, `07/60..65`). |
| **natartos** (`grom-labs/natartos`) | Goggles 3 | AGPL-3.0 | Public `LD_PRELOAD` mod loader pattern (`enabled/<so>`, `/vendor` deployment). |
| **tinkerglass** | Goggles 3 | Open source | Non-destructive `/data` + `/vendor/tinkerglass` mod platform and PC Display mod (protobuf over USB `ff/54/03` / TCP `42420`). |
| **Twotoz / C5VRX** | ESP32-C5 (standalone dongle) | GPL-3.0-only | $5 analog 5.8 GHz VRX: ESP32-C5 Wi-Fi 6 PHY `MODEM_DIAG` + BitScrambler WBFM demod, resistor-DAC CVBS out; D32-R2 phase-delta demodulator, browser flasher, range-test videos. Landscape entry only — GPL code does not merge into this MIT tree; algorithms are clean-room input. |
| **Twotoz / GxVRX** | Goggles 2 & 3 | — | Browser (WebUSB) root-ADB tool for Goggles 2 fw V01.05 via DUML SSID shell injection (`/data/enable_uvc` marker, see [zv900-goggles2-recon](../root-and-security/zv900-goggles2-recon.md)); Goggles 3 "not started, no root" per their README — our G3 surface map (session root, Sparrow2 parity) is the complementary half. An N3 session-root port was drafted and withdrawn (`#2`); the N3 work continues on the analog side. |
| **Raven** (`raven-analog/raven`) | Goggles 3 (`fw 01.00.1600`) | AGPL-3.0-or-later | Full analog 5.8 GHz receiver: QuadFusion coherent four-antenna combine on the Sparrow2 CP, FM phase on the AP, FM_S8 over USB, NEON CVBS decode onto the native `VIDEO0` plane under the DJI OSD; `ANALOG` entry in *Select Aircraft*, web flasher, band scan. One profile (`g3_1600.json`); the N3 gap is written down in [PR #4](https://github.com/raven-analog/raven/pull/4) (two live chains, different quiet window, CP unported). Vendors our MIT `fm_cvbs_demod.h`. |
| **Twotoz / OpenPocketTX, triversity** | ESP32-C5/S3 TX + 3-way FPGA diversity RX | — | Transmitter firmware and multi-receiver diversity bench hardware; natural cross-bench partners for the TXDFE POCs (poc-backlog §2.4). |

| **OpenDJI** (this repo) | Goggles N3 & G3 | **MIT** | Clean-room MIT loader & UI/SDR mods, standalone Python DUML client, safe partition backup/restore (`safe_restore`), and **internal Sparrow2 SDR + FM-CVBS stack**. |

---

## Position on closed ecosystems

OpenDJI is MIT and owner-controlled end to end. It does not integrate device-locked,
account-gated plugin platforms, and it redistributes no vendor binaries: everything in this
repository is either original code or public protocol documentation, and mods run through
the loader described in `mods/README.md`.

---

## Analog-receiver work built on OpenDJI

Several forks and one independent project extend the analog receive path. They are listed
here for landscape tracking only; no code, note or asset from them is copied into this
repository. Where a claim is unproven on the originator's own hardware, it is marked so.

| Project | What it adds | Licence | Status on its own hardware |
|---|---|---|---|
| SlayMedia fork (`feat/sdr-safety-guards`) | `line_ok[]` + nearest-good-row interpolation; AGC override that rewrites a link-context gain byte every 1 ms; overloaded-frame drop; per-line antenna diversity; 16 ms → 8 ms capture window | MIT (OpenDJI) | Host tests only; the gain-byte offset and link-context base are unverified |
| FelipeCris PR #6 (`analog-v2`) | Demod rewrite: 5-tap video FIR, sync-height tracking, sub-sample H-sync edge interpolation, PAL swinging burst + one-line delay; lower gate threshold; holdover with snow on fades; `IQ_FLAG_WAIT_ACTIVE` + post-freeze wrap fix | MIT (OpenDJI) | Host tests only; the hook change is "pending hardware test" |
| MacieGx PR #5 / G3 `1600` recon | Live NTSC decode on G3 `01.00.1600` at `-38 dBm`, FFT fallback at `-66 dBm` | MIT (OpenDJI) | Live, one unit |
| free-visor / `fuck-visor` (independent) | Colour-killer rewrite, interlace relock, VBI blanking, capture-gap staging; daemon variants with workers, on-radio FM demod, antenna-pair pick and fast read; ESP32-S3 test transmitter; offline simulator | MIT + GPL-3.0 (`sim/`, `transmitter/`) | Mixed: some fixes live on air, several marked "built, not run live", one unit, fw `1600` |

Two things this comparison changed in OpenDJI:

1. **Decoder gap handling.** A capture window starts mid-field, so the lines decoded before
   its first V-sync cannot be addressed by row. OpenDJI now stages them and places them from
   that V-sync (`fm_cvbs_reset_line()`); the same mechanism gives a large luma-PSNR gain in the
   host test for a simulated `4 ms` gap.
2. **Colour killer.** A real radio chain can attenuate the `3.58 MHz` burst well below the
   nominal `40 IRE`, so a fixed amplitude window drops colour. OpenDJI now gates the burst on
   power measured against the noise in the same window, with hysteresis and a bounded chroma
   gain compensation.

The radio-side limits those projects report (a `507 ms` receive cycle and a capture stall)
are recorded in [`analog-receive-cycle.md`](analog-receive-cycle.md) and are upstream of the
decoder.

A wider survey — tinkerglass PR #84, `tinkerglass-upstream` and AnalG3N — with the licence
boundary and a ranked list of what to adopt, is in
[`analog-ecosystem-and-borrowables.md`](analog-ecosystem-and-borrowables.md).
