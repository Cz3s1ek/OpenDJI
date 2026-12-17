# POC Backlog — Prioritized Experiment List

### N3 video priorities after the 16 December integration

1. **N3-01H.** Explain three missing fields at synthetic DMA boundaries.
   Keep the unknown-gap control and require evidence of source continuity
   before carrying phase. Compare actual, repaired and held row counts.
2. **N3-02.** Validate simultaneous, independently responsive lanes before
   comparing single, dual and four-way reception on the same samples.
3. **Panel acceptance.** Measure unique presented fields, repeats and
   latency with moving video. [Replay results](n3-bench.md) and [source
   evidence](n3-analog-cadence.md) describe separate stages.

The [G3 scheduling test](analog-receive-cycle.md) found no visual gain.
Keep that experiment separate from the receiver defaults.

**Purpose:** the standing experiment queue for the Sparrow2 radio work. Scope decision
(2026-12-10): transmit experiments are in scope; the earlier RX-only framing is retired.
The bench rule of thumb stays an engineering practice, not a policy: lowest power first,
dummy load / attenuator between a TX and anything shared, and no shared-spectrum runs
while a bench transmission is live.

**Status:** ☐ not started · 🔄 in progress · ✅ done (linked) · ⛔ blocked.

**Why test on-die demodulation?** An earlier, unverified design report
described FM demodulation on Sparrow2 with 2×2 reception, strongest-input
roaming and no raw I/Q transfer over USB. OpenDJI measurements establish
the bandwidth constraint independently. `CMD_IQ_STREAM_RAW` tops out at ~25.5 MB/s while 2×2 at 15.36 MSPS needs 61.4 MB/s, and
the firmware-driven ~507–519 ms receive cycle (live-reproduced, see
[FINDINGS_LOG](../FINDINGS_LOG.md) 12-08) rotates gain across chains with ~0.33 duty in
the strong phase. The tests below evaluate whether moving work onto the die
can reduce the transfer load.

---

## 1. On-die datapath

| # | POC | Goal | Approach | State |
|---|---|---|---|---|
| 1.1 | **Fixed-point demod core for the M7** | run the FM-CVBS chain inside the die so only demodulated video crosses USB | freestanding, no-libc demod core derived from [`fm_cvbs_demod.c`](../../sdr/fm_cvbs_demod.c) / `fm_s8_ap.h` LUT math; host test proves it on the synthetic VTX signal before any on-die run | 🔄 core landed (`fm_fe_m7.c`: host test ALL PASS, 30/30 sync edges, track RMSE 0.28 %; 732 B / 0 B bss on Cortex-M7; hook cmd + on-die cycle measurement pending) |
| 1.2 | **M7 hook plumbing for demod output** | stream demodulated CVBS (not I/Q) over `usb0bulk10` | `CMD_FM_FE_BENCH` (id 64) live: **AP core clock ~622 MHz** (first direct measurement), naive device-memory front-end **~189 cyc/sample** → 4.7× over budget at 15.36 MSPS, 2.3× at 7.68. Path: bulk-copy + cached processing + division-free phase (~40 cyc/sample budget at 15.36) — feasible but tight; streaming CVBS output is the next build step | ✅ measured (2026-12-10) |
| 1.3 | **AGC / gain-state ride** | kill the dead phase of the ~507 ms cycle without touching the scheduler | freeze or rewrite the gain-state byte (`0x0a→0x2b→0xec`, table `0x71216180`, 88×0x38, gain byte `+0x27`) during the strong phase; measure with `gate-scan` | ☐ |
| 1.4 | **L1C2 scheduler rewrite (volatile)** | shorten the ~507–519 ms receive cycle at the source | patch the L1C2 scheduler in RAM via the proven LK staging path; target <100 ms cycle; verify with `gate-scan` (511/519 ms baselines recorded) | ☐ |
| 1.5 | **Non-USB datapath census** | establish what physical paths exist die → E3T besides USB | full `/proc/device-tree` enumeration on G3, pin/GPIO inventory while `dji_sdrs_agent` holds the interfaces (also yields the FEM/PA GPIO map, see 2.2) | ✅ census live: 16 I2C / 8 SPI / 4 UART (3 enabled), **CSI-in disabled** — no enabled non-USB die↔SoC path; on-die demod must still emit over USB bulk (see `sparrow2-g3-live-surface-scan.md` §3) |
| 1.6 | **Display injection via the stock pipeline** | remove the 921 KB `sdr-canvas.bin` file round-trip before realtime lands (it caps at ~55 MB/s / 60 fields/s and burns CPU) | shm-canvas landed: `canvas_shm.h` seqlock (fence-correct, freestanding) + daemon `--canvas-shm` (mmap publish, `.bin` fallback) + mod mmap-first reader; race-proven on real SMP (2 processes, 500 snaps, 0 torn). **Daemon side live-verified on G3 (2026-12-15, fw 01.00.1600, VTX 5658 MHz): `.shm` created lazily on first publish (921664 B), header magic `OSDR` + 640×360 + live telemetry valid, seqlock advances (seq 92→608 over ~3 s), and the `.bin` fallback stays stale (mtime frozen) while shm is live.** **Mod side live-verified same day:** NDK r27c build via the `opendji-mods-builder` docker image; loader loads all 8 mods; `mod_sdr_view` logs `canvas: shared-memory mmap ok` and blits the shm frame 2×-scaled centered into the two `1920×1080×4` dmabuf surfaces — visually confirmed on-device (canvas HUD + band structure match the pulled `.shm` PNG). Direct-render into the mmap and hardware scaling are the follow-ups | ✅ |

## 2. Transmit path

| # | POC | Goal | Approach | State |
|---|---|---|---|---|
| 2.1 | **TXDFE carrier bring-up** | first proof that the TX chain radiates at all | `s2_ap_hook_g3_tx.bin` build exists (`ODJI_TX_ENABLE=1`); minimal TX descriptor per the mapped builder (L1C `0x71018298`), lowest `pwr.bin` step, TX DMA `0x52081000` trigger `+0x64`; dummy load + attenuator, verify on a reference receiver | ☐ |
| 2.2 | **FEM/PA GPIO map** | find the front-end enables `dji_sdrs_agent` holds | static half done: `fem_power_pin` G3/P0/I3 + `sys_power_pin` G3/P0/I0 from `dji.json` (`sa_rf_power_pin_ctrl`), plus the P1/S1/hub reset surface ([sdrs-agent-surface.md](radio-control-and-telemetry.md#radio-service-observations)); bench half pending | 🔄 |
| 2.3 | **`pwr.bin` re-point** | establish TX power control granularity | write a custom power table at `0x73000000 + k*0x2000` (15 × 8192 int8, `-100` sentinel) and observe whether CP loads it; also dump/analyze the 15 stock tables | ☐ |
| 2.4 | **Cross-bench** | calibrate our RX against an independent TX and vice versa | replay `ODJI_DUMP_CVBS`/`ODJI_DUMP_IQ16` files (built for exactly this) on community TX hardware; run our TXDFE against `C5VRX`-class receivers | ☐ |

## 3. New hardware track

| # | POC | Goal | Approach | State |
|---|---|---|---|---|
| 3.1 | **ZV900 (Goggles 2) recon** | extend the stack to the third goggle | public root-ADB exists for fw `V01.05` (GxVRX browser tool); port the DUML client + LK methodology, dump the radio die, identify the Sparrow2 generation | 🔄 static recon done: SSID-injection vector + command table mapped (`zv900-goggles2-recon.md`); hardware pending |

## 4. Record decoded video

| # | POC | Goal | Approach | State |
|---|---|---|---|---|
| 4.1 | **DVR — record the decoded picture** | review a session without the radio: record what the user saw, not raw I/Q | design landed ([`analog-dvr-design.md`](analog-dvr-design.md)): field-boundary tap from the demod framebuffer (ring + drop policy), sanitized AUs, hardware H.264 via the firmware's `codec_h264e_e3t.ko` (bring-up via the existing `e3t_h264_testenc`), Annex-B on device + host-side MP4 mux, SAR-aware; pure helpers (`dvr_ring/_au/_mux`) host-test first | ☐ design landed, implementation pending |

---

## Method notes

- License boundary: community analog projects are GPL-3.0; this repo is MIT. Algorithms
  and measurements are fair input (clean-room), code is not.
- Every on-die change stays volatile (LK staging, RAM hooks) until the unsigned-`SDRH`
  flash question ([sparrow2-architecture.md](sparrow2-architecture.md), "Untested /
  Scoped") is settled deliberately; restore is `setprop dji.sdrs_agent_service 1` or a
  power cycle.
- Related state: [tx-path.md](tx-path.md) (TX chain map), [analog-receive-cycle.md](analog-receive-cycle.md)
  (the ~507 ms cycle), [cpu-budget-and-fast-path.md](cpu-budget-and-fast-path.md) (host
  decode budget), [rxdfe-and-iq-streaming.md](rxdfe-and-iq-streaming.md) (streaming limits).
