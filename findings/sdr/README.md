# Receiver research

[All findings](../README.md) · [Receiver software](../../sdr/README.md) · [G2 bench guide](../../docs/guides/g2-analog.md)

Start with [Pigeon](pigeon-zv900-architecture.md) for Goggles 2 or
[Sparrow2](sparrow2-architecture.md) for N3 and Goggles 3.
For measurements, check the device, build and method in the linked report.

## Follow the signal

| Stage | Evidence | Implementation |
|---|---|---|
| Antenna selection | [Paths and gain](antenna-paths-and-combos.md) · [G3 four-antenna study](tinkerglass-4ant-20mhz.md) | [Diversity](../../sdr/rx_diversity.c) |
| IQ capture and DMA | [Capture boundaries](field-aligned-capture.md) · [Tinkerglass transport](tinkerglass-iq-transport.md) | [Sample reader](../../sdr/s2_sdr_daemon.c) |
| Transport | [USB measurements](m7-usb-throughput.md) | [Bulk transfers](../../sdr/usb_bulk.c) |
| FM and CVBS | [Sync and colour](analog-intake-chroma-snr.md) · [CPU budget](cpu-budget-and-fast-path.md) | [Decoder](../../sdr/fm_cvbs_demod.c) |
| Display and recording | [Field cadence](n3-analog-cadence.md) · [DVR design](analog-dvr-design.md) | [Viewer](../../mods/mods/sdr-view/README.md) |

## N3 validation

The [N3 bench](n3-bench.md) separates earlier device replay from the newer
offline decoder tests. The 59.943 fields/s average includes 212 missed deadlines
in 1,799 attempts. The [four-input comparison](n3-quad.csv) uses synthetic data.
A [separate N3 hardware report](third-party-sdr.md#four-chain-reception-and-field-timing)
records four active lanes. Local verification of input independence, antenna
mapping and per-field delivery is still open.

[Regression script](../../sdr/test_n3_ap8.sh) · [Open experiments](poc-backlog.md) · [External designs](third-party-sdr.md)

## Capture and timing

For gaps between captures, start with the [corrected offline test](rx-timing.md#corrected-test20).
Compare the [timing replay](rx-timing.md) with the [field alignment design](field-aligned-capture.md).
The [transient tests](rx-transients.md) cover synchronization within a damaged picture.

| Document | Summary | Status |
|---|---|---|
| [`sdr/rxdfe-and-iq-streaming.md`](rxdfe-and-iq-streaming.md) | Volatile AP hook (`0x00051000`, `usb0bulk10` `27.37 MB/s`), `RXDFE2/3` → `0x50020000` Ch1 DMA → `0x731d8000`, `15.36/30.72/61.44 MSPS` 2×2 MIMO I/Q, Band 4 expansion (`5470.5–5969.5 MHz`), L1C `bw_code` & `g_link_ctx`, zero-copy `CMD_IQ_STREAM_RAW` | ✅ / ⚠️ |
| [`sdr/dump-engine-cfg.md`](dump-engine-cfg.md) | What the dump engine cfg word actually selects: stock writes only `0x00103100` (post) and `0x00130001` (raw); no stride/divider/window register; sweep plan and recovery | ⚠️ static |
| [`sdr/field-aligned-capture.md`](field-aligned-capture.md) | Capture-then-slice V-sync alignment, why arm-after-detection cannot work (1 ms tick vs 15.36 MSPS), timing budget and correlation test | ⚠️ offline |

## Antennas and gain

Read the [gain measurements](analog-receive-cycle.md#radio-gain-measurements) alongside the receive cycle.
For clipped samples, see [antenna diversity](clip-diversity.md).

| Document | Summary | Status |
|---|---|---|
| [`sdr/analog-receive-cycle.md`](analog-receive-cycle.md) | `~507 ms` radio receive cycle (period reproduced on G3 fw `1400`: `511/519 ms`, all 4 chains in lockstep), `0x5002005c` DMA-pointer capture stall, gain table at `0x71216180`, dead-phase antenna behaviour | ✅ period / ⚠️ rest external |
| [`sdr/antenna-paths-and-combos.md`](antenna-paths-and-combos.md) | Complete antenna map: 4 single chains, all 6 two-chain pairs x MIMO/DIV/COMBINE, raw mask specs, route interaction, lane mapping, `ant-survey`, live N3 `30/30` + `23/23` and G3 `115/115` matrix cells | ✅ / ✅ |

## Analog video

[Processing budget](cpu-budget-and-fast-path.md) · [Host CPU observations](../firmware/analog-cpu-re.md)

| Document | Summary | Status |
|---|---|---|
| [`sdr/analog-fm-cvbs-and-ui.md`](analog-fm-cvbs-and-ui.md) | `s2_sdr_daemon`, 47-ch scanner, `<100 ms` `DIGITAL ↔ ANALOG`, ODJI UI IPC bridge, freestanding NTSC/PAL FM-CVBS demodulator (noise-gated colour killer, capture-gap line placement, interlace relock, VBI blanking; 11-test host suite), linear-polarization note | ✅ / ⚠️ |
| [`sdr/analog-intake-chroma-snr.md`](analog-intake-chroma-snr.md) | Intake contract (`fm_cvbs_push_*`, gap semantics), real `est_snr_db`, published 30..0 dB degradation curve ([CSV](fm-cvbs-snr-sweep.csv)), progressive chroma (full/2-line/4-line/mono) | ✅ host |
| [`firmware/analog-cpu-re.md`](../firmware/analog-cpu-re.md) | Analog CPU RE: stock CPU pinning (`dji_glasses` CPU3, `dji_media_server` CPU1+2), `sys_perf_monitor`, event-driven EW/compositor, hardware DVR, `dji.media_server` stop, ACPU 1.2 GHz hint, M7 P1/P2/P4, c2d limits | ⚠️ static |

The [G3 measurement at 5865 MHz](analog-intake-chroma-snr.md#12-pal-live-on-g3-timing-path-verified-but-the-source-is-not-a-vtx-2026-12-10)
locked onto the ESP32-C5 noise pattern without recovering a picture.
Check image structure as well as timing when evaluating a new decoder.

## USB throughput

Start with [M7 throughput](m7-usb-throughput.md), then compare the host and device queues.

| Document | Summary | Status |
|---|---|---|
| [`sdr/urb-pool.md`](urb-pool.md) | Ordered depth-N host bulk-IN path (`sdr/usb_bulk.c`): K URBs of S bytes, sequence-ordered reassembly, refill-before-consume, sync fallback; host tests prove ordering/short/failed-URB/fallback; `bench-async` chunk × depth matrix and the 31/67/94 MB/s pool-dependent prediction | ⚠️ host-verified (no hardware yet) |
| [`sdr/usbdev-bulk-pool.md`](usbdev-bulk-pool.md) | **The device-side cap.** The stock `f_bulk` class moves one `0x800`-byte pool element per DMA (`usbd_bulk_init` 0xa458 stores `(0x800,5)` twice; `usbd_bulk_write` 0xab80 loops `min(cap, remaining)`), so 64 KiB is 32 submissions and the saturation is 62.8 µs/element = ~31 MB/s. `CMD_USB_POOL` (id 19) reports the five elements read-only and, in an `ODJI_USB_POOL_WIDEN=1` build, rewrites `buf`/`cap` to widen them | ⚠️ static + build; bench plan, no hardware run |
| [`sdr/m7-dcache.md`](m7-dcache.md) | Ring moved out of stock's `HARQRAM0` into the quiet 512 KiB at `0x73340000` (4 subframes = 4 ms at `bw=4` + 32 KiB frame buffer, default on, `-DODJI_RING_QUIET=0` reverts); clean-room M7 write-back D-cache window in MPU `R13` with overlap + core-wide interlocks, default off (`-DODJI_M7_DCACHE=1` + `a3` bit 25); `quiet_window_probe.py` bench step with a positive control; G3 refuses | ⚠️ offline (model + probe, no hardware) |

## Radio architecture and telemetry

[Radio service](radio-control-and-telemetry.md#radio-service-observations) · [Research backlog](poc-backlog.md) · [Prior receiver designs](third-party-sdr.md)

| Document | Summary | Status |
|---|---|---|
| [`sdr/pigeon-zv900-architecture.md`](pigeon-zv900-architecture.md) | Goggles 2 (`ZV900`) **Pigeon** die: `2ca3:5002` USB map, `gpio0` → BootROM `2ca3:0040` → `brload` → LK `18d1:d00d`, `IM*H` PRAK/TBIE plaintext (`TZOS/KERN/LRFS/LDTB` + `RTOS/M0IM/X164/X450/X451`), Pigeon DTB/ICC map, `dji_hdvt_gnd` `SDR_AP_CMD_SDR_DEBUG_READ/WRITE`, ADB-off condition, offline reader `tools/pigeon/`; live LK bringup + `getvar` (`eagle-fpga`, `version:0.5`) and recovery | ✅ live + ✅ offline |
| [`sdr/pigeon-sdr-command-map.md`](pigeon-sdr-command-map.md) | Pigeon SDR command map: `0xFEEDFACE` hdvt AP→CP frame, all 27 `SDR_AP_CMD_*` set/id values (debug read 3/0x06, write 3/0x07), `hdvt_sdr_debug_read/write` payloads, DUSS route tables, `dji_amt` `popen(cmdstr)` at `vt_gnd/2`, shared status block, live LK path | ⚠️ static + ✅ LK live |
| [`sdr/sparrow2-architecture.md`](sparrow2-architecture.md) | Internal `2ca3:1020` C5 die, `gpio0` → BootROM `2ca3:0040` → `usbfs` `brload` → LK `18d1:d00d` (`eagle-fpga`), `/dev/ttyS1` 20-cmd console, plaintext decryption of all 6 die images (`1.77 MB`) | ✅ |
| [`sdr/radio-control-and-telemetry.md`](radio-control-and-telemetry.md) | `dji_sdrs_agent` (`0x8e`), `hdvt_gnd` (`0x0e`), `set 0x09` gating (`09/0d`, `09/45`, `09/2c`, `09/55`), WLM (`0xee`), `/dev/ttyS1` telemetry, `S2Whole`, GFSK `1403` RE; Pigeon power-off decoded (`0x0049xx` = `dst_host`+`attrib`, `0x0904` = `vt_air:4`), relay path proven dead on stock | ✅ / ❌ |

## Sparrow2 build comparisons

[Build inventory](sparrow2-firmware-map.md) · [SCP observations](sparrow2-scp-firmware.md) ·
[Container formats](sparrow2-container-encryption.md) · [Design options](custom-sdr-firmware-options.md)

| Document | Summary | Status |
|---|---|---|
| [`sdr/sparrow2-g3-live-surface-scan.md`](sparrow2-g3-live-surface-scan.md) | Live census of a production G3: firmware rip vs offline corpus (byte-identical), on-unit `SDRH` blobs, host SoC and partition map, security posture, radio-die efuse window behaviour, LK console/fastboot surface | ✅ |
| [`sdr/sparrow2-g3-1600-variants-and-selinux.md`](sparrow2-g3-1600-variants-and-selinux.md) | G3 `01.00.16.00` (`38460`) `za530_pro`/`wm1695` MD5s, verified `wm1695` AP+L1C symbols & Band 4 live tests, stock `plat_sepolicy.cil`/`vendor_sepolicy.cil` path matrix (`su:s0` vs `adbd` vs `dji_services`) | ✅ |
| [`sdr/sparrow2-maskrom-and-bootrom.md`](sparrow2-maskrom-and-bootrom.md) | Mask-ROM reachability on `zv902`/`zv300`: `keymgr_get_rom*` proven to be efuse/OTP (`0x48043004/08/18`) + hardware AES, `0x00200000`/`0x08000000` shown to be a bitmask-table artifact, BootROM `2ca3:0040` download-only, live hard-fault matrix, AP DRAM (`00000000-3b9fffff`, 954 MiB) readable via `/dev/mem` | ✅ static + live |

The [original analysis bundle](../reversing/raw/g3-maskrom/README.md) accompanies the mask-ROM report.


## Related investigations

- [Earlier receiver choices](third-party-sdr.md#earlier-receiver-choices) and [transmit research](tx-path.md)
- [Sparrow2 and Pigeon comparison](sparrow2-dsp-vs-pigeon-ceva.md) and [later DSP verification](../dsp/n3-live-verification.md)

[ELRS research](elrs-tx-research.md) records the separate transmitter investigation.
