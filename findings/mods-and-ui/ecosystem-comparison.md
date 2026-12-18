# Receiver and UI implementation comparison

## Display ownership and recovery

Source review, 18 December 2026. The [overlay implementation](https://github.com/tinkerglass-org/tinkerglass/blob/90f9dfc94f486417ef50e165d5603a19f1b03ce4/docs/architecture.md)
uses an exclusive lock for one producer and sends premultiplied pixels to
the UI thread. A disabled root group receives changed regions. Check that
a busy UI, a popup, hidden GUI or loss of the producer releases the overlay
without intercepting input.

A [separate OSD implementation](https://github.com/tinkerglass-org/tinkerglass-mod-qol/blob/e83f0f30edd7eb37288b2fb7b288ec0800728150/qol.c)
tracks `DuOSDView`, `DuOSDOALayer`, `DuOSDRecordAndCapture` and
`DuOSDRecordIndicators`. It restores original opacity and leaves focus
and visibility ownership with the stock UI. Test warning visibility and
restoration independently on each build. These class names do not establish
binary compatibility across headsets.

The table describes published implementations for DJI headsets and related
receiver hardware. Source review establishes what each project implements.
Device measurements are identified separately and apply only to the tested
firmware. Listing a project indicates no affiliation or endorsement.

---

## Open-source projects

| Project | Target | License | What It Provides |
|---|---|---|---|
| **N3 ADB utility** (`E420Z/DJI-GOGGLE-N3-ADB-ROOT-SHELL-APP`) | Goggles N3 (`fw 0900`) | MIT + AGPL | `dji_blackbox` `19/31` RCE → ADB root, `sys_perf` hook chain, OMX `vc8000d -> extra_blending` PC video-in (`5572`), `libew_gls` menu slot map, `dmabuf` overlay SDK. |
| **toolya** (`grom-labs/toolya`) | Goggles 3 (`ZV902`) | AGPL-3.0 | Single-frame DUML session ADB-root enable (`0x1b`, `07/60..65`). |
| **natartos** (`grom-labs/natartos`) | Goggles 3 | AGPL-3.0 | Public `LD_PRELOAD` mod loader pattern (`enabled/<so>`, `/vendor` deployment). |
| **tinkerglass** | Goggles 3 and [N3 trial](../root-and-security/n3-root-and-persistence.md#3-vendor-so-dt_needed-carrier-survey-2026-12-08) | Open source | Non-destructive `/data` + `/vendor/tinkerglass` mod platform and PC Display mod (protobuf over USB `ff/54/03` / TCP `42420`). |
| **C5VRX** | ESP32-C5 (standalone dongle) | GPL-3.0-only | $5 analog 5.8 GHz VRX: ESP32-C5 Wi-Fi 6 PHY `MODEM_DIAG` + BitScrambler WBFM demod, resistor-DAC CVBS out; D32-R2 phase-delta demodulator, browser flasher, range-test videos. Landscape entry only — GPL code does not merge into this MIT tree; algorithms are clean-room input. |
| **GxVRX** | Goggles 2 & 3 | — | Browser (WebUSB) root-ADB tool for Goggles 2 fw V01.05 via DUML SSID shell injection (`/data/enable_uvc` marker, see [zv900-goggles2-recon](../root-and-security/zv900-goggles2-recon.md)); The reviewed README listed no G3 implementation. OpenDJI documents its G3 measurements separately. An N3 session-root port was drafted and withdrawn (`#2`); the N3 work continues on the analog side. |
| **Raven** (`raven-analog/raven`) | G3 1600 and N3 0900 | AGPL-3.0-or-later | Full analog 5.8 GHz receiver: QuadFusion coherent four-antenna combine on the Sparrow2 CP, FM phase on the AP, FM_S8 over USB, NEON CVBS decode onto the native `VIDEO0` plane under the DJI OSD; `ANALOG` entry in *Select Aircraft*, web flasher, band scan. The [original N3 gap](https://github.com/raven-analog/raven/pull/4) is partly superseded by a [four-chain device report](../sdr/third-party-sdr.md#four-chain-reception-and-field-timing). Vendors our MIT `fm_cvbs_demod.h`. |
| **OpenPocketTX, triversity** | ESP32-C5/S3 TX + 3-way FPGA diversity RX | — | Transmitter firmware and multi-receiver diversity bench hardware; proposed comparison only (poc-backlog §2.4). |
| **OpenDJI** (this repo) | Goggles 2, Goggles 3 and Goggles N3 | **MIT** | Clean-room MIT loader & UI/SDR mods, standalone Python DUML client, safe partition backup/restore (`safe_restore`), a Pigeon receiver on G2 and the internal Sparrow2 SDR and FM-CVBS stack on G3/N3. |

---

## Position on closed ecosystems

OpenDJI is MIT and owner-controlled end to end. It does not integrate device-locked,
account-gated plugin platforms, and it redistributes no vendor binaries: everything in this
repository is either original code or public protocol documentation, and mods run through
the loader described in `mods/README.md`.

---

## Analog-receiver work built on OpenDJI

The table compares receiver designs. Each result applies to the hardware
and revision in its source. This survey imported no code or assets.

| Project | What it adds | Licence | Status on its own hardware |
|---|---|---|---|
| Receiver safeguards (`feat/sdr-safety-guards`, SlayMedia fork) | `line_ok[]` + nearest-good-row interpolation; AGC override that rewrites a link-context gain byte every 1 ms; overloaded-frame drop; per-line antenna diversity; 16 ms → 8 ms capture window | MIT (OpenDJI) | Host tests only; the gain-byte offset and link-context base are unverified |
| PR #6 (`analog-v2`) | Demod rewrite: 5-tap video FIR, sync-height tracking, sub-sample H-sync edge interpolation, PAL swinging burst + one-line delay; lower gate threshold; holdover with snow on fades; `IQ_FLAG_WAIT_ACTIVE` + post-freeze wrap fix | MIT (OpenDJI) | Host tests only; the hook change is "pending hardware test" |
| PR #5 / G3 `1600` recon | Live NTSC decode on G3 `01.00.1600` at `-38 dBm`, FFT fallback at `-66 dBm` | MIT (OpenDJI) | Live, one unit |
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
are recorded in [`analog-receive-cycle.md`](../sdr/analog-receive-cycle.md) and are upstream of the
decoder.

A wider survey — tinkerglass PR #84, `tinkerglass-upstream` and AnalG3N — with the licence
boundary and a ranked list of what to adopt, is in
[`analog-ecosystem-and-borrowables.md`](analog-ecosystem-and-borrowables.md).
