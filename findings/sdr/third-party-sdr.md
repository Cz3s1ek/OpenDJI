# SDR receiver implementations and evidence

[Jump to earlier receiver choices](#earlier-receiver-choices)

External implementations provide comparisons. Timing figures below belong
to the cited implementation unless explicitly identified as OpenDJI measurements.

## Quad-channel processing in the public G3 implementation

The public [Raven source](https://github.com/raven-analog/raven)
([project site](https://ravenanalog.org/), AGPL-3.0-or-later) was available
on 2026-12-13 (reviewed revision `f118ed2`). It derives from `wiekstras/DJIGoggles3Analog` and the
Tinkerglass analog mod. Source inspection supersedes the preliminary
2026-12-12 account of where demodulation and fusion execute.

| Processing stage | Evidence in the reviewed tree |
|---|---|
| AP phase demodulation | `quad_iq16_phase` in `s2/demods/fm_quad/quad_phase.S` takes about 21.9k cycles per 1024 samples on the M7. |
| E3T video decoding | `device/rk_cvbs_demod.c` uses fixed-point NEON. The tree includes OpenDJI's `fm_cvbs_demod.h` under `third_party/opendji/`. |
| CP fusion | `s2/rk_cp_fusion.c` takes 28–36k cycles per 1024 samples. The CP overlaps this work with the AP phase step for the previous chunk. |
| Combining | `quad8_weights` probes the envelope by block. `quad8_iq` combines four lanes coherently before demodulation and retains phase across blocks in `state->previous`. |
| CP–AP handoff | A mailbox job at `0x611ff000` points to two 4 KiB output slots at `0x611f0000`. Sample data resides in the slots. |

OpenDJI independently measured the M7 phase and A55 decode stages. Its
host-side `combine` modes operate after demodulation. The AP8 path peaked at
about 5 MSPS of phase output even with arithmetic stubbed out
([capture measurements](analog-intake-chroma-snr.md), §15.1). That result
motivates evaluating the CP separately. It does not establish a universal
limit on AP throughput.

The reviewed ring spans `0x732f0000..0x733a3fff`, with six 1 ms subframes
at 10 MHz or three at 20 MHz. On N3 0900, stock L1C stores live I/Q in
HARQRAM0 and ends its pool at `0x73340000`. The observed quiet 512 KiB
window was `0x73340000..0x733bffff`. The reviewed tree shipped only
`g3_1600.json`. Its layout cannot be assumed safe on N3 (`zv300`).
See the [N3 port notes](https://github.com/raven-analog/raven/pull/4).
The comparison uses published measurements. No AGPL implementation code
was imported into OpenDJI.

## Gain and receiver transients

The Tinkerglass analog mod pull requests were reviewed locally on 2026-12-12.
[Receiver transient measurements](rx-transients.md) compare published bench
figures with local observations. The [gain register analysis](fast-gain-in-radio.md)
covers the register interpretation.

## HDZero / Artosyn ArtLynk

See also [digital video reception](../digital-video/README.md).

## Earlier receiver choices

### Evaluated & Rejected External Analog Routes (Historical Record)

Early in the investigation (2026-11-30 to 2026-12-03), before the Sparrow2 BootROM/LK console and internal `RXDFE2/3` I/Q stream were unlocked, several external hardware and proprietary software paths were researched. All five routes below were **explicitly rejected** as project direction on 2026-12-06 in favor of a 100% internal, open-source Sparrow2 SDR implementation.

| ID | Rejected Route | Why Evaluated / Why Rejected |
|---|---|---|
| **R1** | `kepyur`, `wifi-sdr`, `devourer` (Realtek Wi-Fi chip as SDR) | Works externally on PC/Android, but requires external RF hardware and does not use the goggles' built-in Sparrow2 radio. |
| **R2** | RTL8812BU / RTL8822B USB Wi-Fi dongles (e.g. Archer T3U Plus) | Tested externally in third-party `goggles3-analog` setups; requires hanging an external dongle off USB-C OTG (which also drops ADB) instead of solving internal SDR. |
| **R3** | OpenVRX / C5VRX or other external analog receivers | External VRX pucks only use the goggles as a display for a separate RF receiver. |
| **R4** | HDMI / AVIN adapters, UVC capture, or "PC in the loop" for analog | Note: `pc-display` (TCP 5572 H.264 OMX tunnel) remains valid for **digital PC-to-goggles video display**, not as an analog RF solution. |
| **R5** | Paid / device-locked proprietary plugin ecosystems | Incompatible with OpenDJI's goals (MIT open source, no accounts, no device-locked binaries). |

With [`sparrow2-architecture.md`](sparrow2-architecture.md), [`rxdfe-and-iq-streaming.md`](rxdfe-and-iq-streaming.md), and [`analog-fm-cvbs-and-ui.md`](analog-fm-cvbs-and-ui.md) verified on retail N3 hardware, analog 5.8 GHz reception runs inside the goggles' own Sparrow2 + E3T SoC with zero external RF hardware.
