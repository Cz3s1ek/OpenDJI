# OpenDJI Findings Index

Master index of verified research on **DJI Goggles N3 (`ZV300`)**, **DJI Goggles 3 (`ZV902`)** and **DJI Goggles 2 (`ZV900`)**.
Status badges: ✅ live-verified on hardware · ⚠️ static RE / host-verified / partial · ❌ disproven (scoped by date & method).

- **Quick lookups:** [`LEXICON.md`](LEXICON.md) (addresses, registers, frames, paths) · [`FINDINGS_LOG.md`](FINDINGS_LOG.md) (chronological ledger) · [`reversing/README.md`](reversing/README.md) (function index across N3 and G3 builds)

---

## 1. Sparrow2 SDR & Analog Reception

| Document | Summary | Status |
|---|---|---|
| [N3 decoder and antenna bench](sdr/n3-bench.md) | N3-01/02 replay, 40 gap cases, unique fields, NEON, DMA boundaries and four-way simulation | Earlier on-device replay and current offline tests |
| [Analog DVR design](sdr/analog-dvr-design.md) | Capture, encoder and recording budget | Design only |
| [N3 analog video and cadence](sdr/n3-analog-cadence.md) | ZV300 repository survey, antenna selection, demodulation, and display timing | External reports + offline replay |
| [`sdr/sparrow2-architecture.md`](sdr/sparrow2-architecture.md) | Internal `2ca3:1020` C5 die, `gpio0` → BootROM `2ca3:0040` → `usbfs` `brload` → LK `18d1:d00d` (`eagle-fpga`), `/dev/ttyS1` 20-cmd console, plaintext decryption of all 6 die images (`1.77 MB`) | ✅ |
| [`sdr/pigeon-zv900-architecture.md`](sdr/pigeon-zv900-architecture.md) | Goggles 2 (`ZV900`) **Pigeon** die: `2ca3:5002` USB map, `gpio0` → BootROM `2ca3:0040` → `brload` → LK `18d1:d00d`, `IM*H` PRAK/TBIE plaintext (`TZOS/KERN/LRFS/LDTB` + `RTOS/M0IM/X164/X450/X451`), Pigeon DTB/ICC map, `dji_hdvt_gnd` `SDR_AP_CMD_SDR_DEBUG_READ/WRITE`, ADB-off condition, offline reader `tools/pigeon/`; live LK bringup + `getvar` (`eagle-fpga`, `version:0.5`) and recovery | ✅ live + ✅ offline |
| [`sdr/pigeon-sdr-command-map.md`](sdr/pigeon-sdr-command-map.md) | Pigeon SDR command map: `0xFEEDFACE` hdvt AP→CP frame, all 27 `SDR_AP_CMD_*` set/id values (debug read 3/0x06, write 3/0x07), `hdvt_sdr_debug_read/write` payloads, DUSS route tables, `dji_amt` `popen(cmdstr)` at `vt_gnd/2`, shared status block, live LK path | ⚠️ static + ✅ LK live |
| [`sdr/rxdfe-and-iq-streaming.md`](sdr/rxdfe-and-iq-streaming.md) | Volatile AP hook (`0x00051000`, `usb0bulk10` `27.37 MB/s`), `RXDFE2/3` → `0x50020000` Ch1 DMA → `0x731d8000`, `15.36/30.72/61.44 MSPS` 2×2 MIMO I/Q, Band 4 expansion (`5470.5–5969.5 MHz`), L1C `bw_code` & `g_link_ctx`, zero-copy `CMD_IQ_STREAM_RAW` | ✅ / ⚠️ |
| [`sdr/dump-engine-cfg.md`](sdr/dump-engine-cfg.md) | What the dump engine cfg word actually selects: stock writes only `0x00103100` (post) and `0x00130001` (raw); no stride/divider/window register; sweep plan and recovery | ⚠️ static |
| [`sdr/field-aligned-capture.md`](sdr/field-aligned-capture.md) | Capture-then-slice V-sync alignment, why arm-after-detection cannot work (1 ms tick vs 15.36 MSPS), timing budget and correlation test | ⚠️ offline |
| [`sdr/analog-fm-cvbs-and-ui.md`](sdr/analog-fm-cvbs-and-ui.md) | `s2_sdr_daemon`, 47-ch scanner, `<100 ms` `DIGITAL ↔ ANALOG`, ODJI UI IPC bridge, freestanding NTSC/PAL FM-CVBS demodulator (noise-gated colour killer, capture-gap line placement, interlace relock, VBI blanking; 11-test host suite), linear-polarization note | ✅ / ⚠️ |
| [`sdr/analog-intake-chroma-snr.md`](sdr/analog-intake-chroma-snr.md) | Intake contract (`fm_cvbs_push_*`, gap semantics), real `est_snr_db`, published 30..0 dB degradation curve ([CSV](sdr/fm-cvbs-snr-sweep.csv)), progressive chroma (full/2-line/4-line/mono) | ✅ host |
| [`sdr/tinkerglass-iq-transport.md`](sdr/tinkerglass-iq-transport.md) | How the Tinkerglass analog mod moves I/Q: usbfs bulk, 128 URBs × 8/16/32 KiB, 1 B/sample phase (8 B/instant for 4 antennas), class pool widened 2→32 KiB gives `31 → 94 MB/s`; decomposition of our 25 MB/s wall into depth-1 host latency + per-transfer cost + ~110 MB/s copy | ⚠️ static (their tree) |
| [`sdr/urb-pool.md`](sdr/urb-pool.md) | Ordered depth-N host bulk-IN path (`sdr/usb_bulk.c`): K URBs of S bytes, sequence-ordered reassembly, refill-before-consume, sync fallback; host tests prove ordering/short/failed-URB/fallback; `bench-async` chunk × depth matrix and the 31/67/94 MB/s pool-dependent prediction | ⚠️ host-verified (no hardware yet) |
| [`sdr/m7-dcache.md`](sdr/m7-dcache.md) | Ring moved out of stock's `HARQRAM0` into the quiet 512 KiB at `0x73340000` (4 subframes = 4 ms at `bw=4` + 32 KiB frame buffer, default on, `-DODJI_RING_QUIET=0` reverts); clean-room M7 write-back D-cache window in MPU `R13` with overlap + core-wide interlocks, default off (`-DODJI_M7_DCACHE=1` + `a3` bit 25); `quiet_window_probe.py` bench step with a positive control; G3 refuses | ⚠️ offline (model + probe, no hardware) |
| [`sdr/usbdev-bulk-pool.md`](sdr/usbdev-bulk-pool.md) | **The device-side cap.** The stock `f_bulk` class moves one `0x800`-byte pool element per DMA (`usbd_bulk_init` 0xa458 stores `(0x800,5)` twice; `usbd_bulk_write` 0xab80 loops `min(cap, remaining)`), so 64 KiB is 32 submissions and the saturation is 62.8 µs/element = ~31 MB/s. `CMD_USB_POOL` (id 19) reports the five elements read-only and, in an `ODJI_USB_POOL_WIDEN=1` build, rewrites `buf`/`cap` to widen them | ⚠️ static + build; bench plan, no hardware run |
| [`firmware/analog-cpu-re.md`](firmware/analog-cpu-re.md) | Analog CPU RE: stock CPU pinning (`dji_glasses` CPU3, `dji_media_server` CPU1+2), `sys_perf_monitor`, event-driven EW/compositor, hardware DVR, `dji.media_server` stop, ACPU 1.2 GHz hint, M7 P1/P2/P4, c2d limits | ⚠️ static |
| [`sdr/analog-receive-cycle.md`](sdr/analog-receive-cycle.md) | `~507 ms` radio receive cycle (period reproduced on G3 fw `1400`: `511/519 ms`, all 4 chains in lockstep), `0x5002005c` DMA-pointer capture stall, gain table at `0x71216180`, dead-phase antenna behaviour | ✅ period / ⚠️ rest external |
| [`sdr/esp32-c5-test-vtx.md`](sdr/esp32-c5-test-vtx.md) | XIAO ESP32-C5 + `esp-sdr-zephyr` `rfprobe`: built/flashed the app image at `0x2000`, `probe tx paint` test image at `5865 MHz`, received on the G3 SDR at `-42 dBm`; host paint script in `tools/esp-c5-vtx/` | ✅ live |
| [`sdr/antenna-paths-and-combos.md`](sdr/antenna-paths-and-combos.md) | Complete antenna map: 4 single chains, all 6 two-chain pairs x MIMO/DIV/COMBINE, raw mask specs, route interaction, lane mapping, `ant-survey`, live N3 `30/30` + `23/23` and G3 `115/115` matrix cells | ✅ / ✅ |
| [`sdr/radio-control-and-telemetry.md`](sdr/radio-control-and-telemetry.md) | `dji_sdrs_agent` (`0x8e`), `hdvt_gnd` (`0x0e`), `set 0x09` gating (`09/0d`, `09/45`, `09/2c`, `09/55`), WLM (`0xee`), `/dev/ttyS1` telemetry, `S2Whole`, GFSK `1403` RE; Pigeon power-off decoded (`0x0049xx` = `dst_host`+`attrib`, `0x0904` = `vt_air:4`), relay path proven dead on stock | ✅ / ❌ |
| [`sdr/rejected-external-routes.md`](sdr/rejected-external-routes.md) | Why external dongles/receivers (`kepyur`, RTL8812BU, OpenVRX, AVIN, paid plugin ecosystems) were rejected in favor of 100% internal Sparrow2 SDR | ❌ (policy) |
| [`sdr/sparrow2-firmware-map.md`](sdr/sparrow2-firmware-map.md) | Static census of all radio images: core set, memory map, per-core module inventory (AP/CP/L1C/L1C2/CP2/DSP/SCP), L1C band table, TXDFE register interface, `pwr.bin` decoding, IPC queues, cross-release identity | ⚠️ |
| [`sdr/tx-path.md`](sdr/tx-path.md) | TXDFE chain end to end (descriptor builder, TX DMA, power tables, FEM enables), the `ODJI_TX_ENABLE` build, and the links that remain unverified | ⚠️ static |
| [`sdr/sparrow2-maskrom-and-bootrom.md`](sdr/sparrow2-maskrom-and-bootrom.md) | Mask-ROM reachability on `zv902`/`zv300`: `keymgr_get_rom*` proven to be efuse/OTP (`0x48043004/08/18`) + hardware AES, `0x00200000`/`0x08000000` shown to be a bitmask-table artifact, BootROM `2ca3:0040` download-only, live hard-fault matrix, AP DRAM (`00000000-3b9fffff`, 954 MiB) readable via `/dev/mem` | ✅ static + live |
| [`sdr/sparrow2-g3-live-surface-scan.md`](sdr/sparrow2-g3-live-surface-scan.md) | Live census of a production G3: firmware rip vs offline corpus (byte-identical), on-unit `SDRH` blobs, host SoC and partition map, security posture, radio-die efuse window behaviour, LK console/fastboot surface | ✅ |
| [`sdr/sparrow2-g3-1600-variants-and-selinux.md`](sdr/sparrow2-g3-1600-variants-and-selinux.md) | G3 `01.00.16.00` (`38460`) `za530_pro`/`wm1695` MD5s, verified `wm1695` AP+L1C symbols & Band 4 live tests, stock `plat_sepolicy.cil`/`vendor_sepolicy.cil` path matrix (`su:s0` vs `adbd` vs `dji_services`) | ✅ |

## 2. Root, SELinux, Recovery & Crypto

| Document | Summary | Status |
|---|---|---|
| [`root-and-security/n3-root-and-persistence.md`](root-and-security/n3-root-and-persistence.md) | N3 `fw 0900` `dji_blackbox` `19/31` RCE → `boot-adb.sh` (`u:r:su:s0`), `sys_perf` rotation behavior, host auto-root, `fw 1000` whitelist fix | ✅ |
| [`root-and-security/n3-permaroot-hunt.md`](root-and-security/n3-permaroot-hunt.md) | Perma-root sweep: `swarm_md_upgrade_task` (`dji_sys`, root, unzips+execs `/blackbox/system/md_upgrade.zip`), `agent_internal_script_upgrade` (`/data/upgrade/temp.zip`), hardcoded FTP creds, no init-service exec from writable paths | ⚠️ static |
| [`root-and-security/o4-airunit-attack-plan.md`](root-and-security/o4-airunit-attack-plan.md) | Air-side plan for O4 Air Unit / Pro (`za530`/`za5305`): same `dji_blackbox` `19/31` RCE at dst `0x1D`, identical USB DUML pipe (`2ca3:0020` MI4 `0x04/0x85`), goggles-route fallback (`ve_air 0x82/0x86`, `s_to_p_air 0xf2`), `UFIE`/PRAK limits, first-session steps and payload list | ⚠️ plan |
| [`root-and-security/rescue-matrix.md`](root-and-security/rescue-matrix.md) | Failure-mode → recovery matrix (12 modes), entry-surface table, standing pre-flight procedure; tools: `tools/rescue/n3_rescue.py`, `tools/safe-restore/safe_restore.py` (full 26-target kit + live write-path `rehearse`) | ✅ live (N3 `fw 0900`, 2026-12-12) |
| [`root-and-security/n3-next-rw-goals.md`](root-and-security/n3-next-rw-goals.md) | Next RW goals (plan): OTA survival (`sys_perf` byte-identical 0900/1000, `/data`+`/blackbox` survive, `19/31` closes) and `/vendor`/UI mods (no N3 vendor persistence; `mod_sounds` first test, `display-hook` hazard) | ⚠️ plan |
| [`root-and-security/n3-duss-event-self-helper.md`](root-and-security/n3-duss-event-self-helper.md) | In-process `duss_event_send_self` helper for the self-host `0x54/0x30` event: 4-byte `bl` patch at `libduml_frwk.so` `0x1a850c` (`0x97ffaf75` → `0x97ffb769`), freestanding aarch64 `odji_patch_bl`, word-checked patch/restore via `dji_services`; not live-tested | ⚠️ offline build |
| [`root-and-security/lk-boot-and-slot-fallback.md`](root-and-security/lk-boot-and-slot-fallback.md) | AP LK A/B (boot0=fw1000/boot1=fw0900 LK, doubly encrypted), UNR0 env key census (30 keys live), `crash_counter` fallback machinery, EXT_CSD[179] mapping, `unrd`/`mmc_utils bootarea` repair, 4 rescue procedures | ⚠️ static |
| [`root-and-security/ap-entry-surfaces.md`](root-and-security/ap-entry-surfaces.md) | 30+ host-reachable surfaces (adbd dual-dead on stock N3, TCP 5555 whenever adbd runs, `wifi_factory` branch dead code, mass-storage LUN = raw userdata RW, wms factory event `setenforce 0` trap), failure-class playbook | ⚠️ static |
| [`root-and-security/update-engine-repair.md`](root-and-security/update-engine-repair.md) | `dji_update_engine` = AOSP recovery (CLI + `/cache/recovery/command`, no DUML), 2-layer verify (TEE fw_verify skipped for unsigned; RPMB anti-rollback never), interrupted-OTA power-cut matrix, `boot_control -m/-c/-e`, safe rewrite procedures | ⚠️ static |
| [`root-and-security/g3-root-and-comparison.md`](root-and-security/g3-root-and-comparison.md) | G3 (`ZV902`, `fw 1400`) session ADB root (`07/60..65`), USB composition switch, shared C5 die, G3-only Iris6/CPLD/input hardware | ✅ |
| [`root-and-security/selinux-and-injection.md`](root-and-security/selinux-and-injection.md) | `su:s0` vs `dji_services` vs `init` boundaries, two-domain `/vendor` push, `unrd_flush` / `allowx` gating, `dcs_server` live behavior, reflective ELF64 loader | ✅ / ⚠️ |
| [`root-and-security/bootchain-ab-and-recovery.md`](root-and-security/bootchain-ab-and-recovery.md) | GPT & `mmcblk0boot0/1`, `UNR0` dual-copy KV spec, `dji_update_engine` `unrd` + `MMC_IOC_CMD` slot flip, 9-gate `safe_restore` & BootROM rescue | ✅ / ⚠️ |
| [`root-and-security/crypto-and-containers.md`](root-and-security/crypto-and-containers.md) | `IM*H` v2, `UFIE` encryption in `1100+`, `TBIE/TKIE` Sparrow2 containers, `flight_record` v14 XOR decode, `dji_ftpd` & keychain | ⚠️ |

## 3. Mods, Display & Ecosystem

| Document | Summary | Status |
|---|---|---|
| [`mods-and-ui/mod-framework-and-bionic.md`](mods-and-ui/mod-framework-and-bionic.md) | `odji-mods` loader (`flock` crash guard, `0.02` load delta), bionic API 28 `LD_PRELOAD` deadlock rule, render health signal, `aw99703-bl` powersave | ✅ |
| [`mods-and-ui/display-compositor-and-ui.md`](mods-and-ui/display-compositor-and-ui.md) | `libew_gls.so`, `dji_display` (51 `'D'` ioctls), `CompositorPriv`, `analog-menu` v0.3.0 + `sdr-view` + `input-guard`, `buzzer-mute`, 1080p60 OMX PC tunnel | ✅ / ⚠️ |
| [`mods-and-ui/ecosystem-comparison.md`](mods-and-ui/ecosystem-comparison.md) | Open tools (E420Z, toolya, natartos, tinkerglass, OpenDJI) compared by target, license and capability | ✅ |
| [`mods-and-ui/analog-ecosystem-and-borrowables.md`](mods-and-ui/analog-ecosystem-and-borrowables.md) | Survey of tinkerglass PR #84, `tinkerglass-upstream` and AnalG3N: architecture, licence boundary, and a ranked list of documentation/features to re-implement clean-room | ⚠️ survey |

## 4. Protocol & Firmware

| Document | Summary | Status |
|---|---|---|
| [`protocol/duml-and-duss.md`](protocol/duml-and-duss.md) | DUML v1 + iAP2/CAN demux, DUSS `logiid2packid`, service & `mb_route_table` map, `duss_event_shell` (`00/89`→`00/8a`), `setup_usb.sh`, AOA `0x53` | ✅ |
| [`protocol/duml-commands-reference.md`](protocol/duml-commands-reference.md) | 404 DUML commands extracted from DJI Fly 1.21.8 | ✅ |
| [`protocol/otg-host-and-field-control.md`](protocol/otg-host-and-field-control.md) | USB-C dual-role hosting (debugfs `mode`, Type-C/TCPM, VBUS regulator), stock `2ca3:0020` composition (RNDIS + mass storage + DUML), rooted `acm,adb`, radio die `2ca3:1020`, and the `tools/field` controller | ⚠️ host-side |
| [`firmware/zv900-firmware-matrix.md`](firmware/zv900-firmware-matrix.md) | ZV900 (Goggles 2) public firmware catalog: `01.01.0000`–`01.13.0000`, sizes/SHA-256, 01.05 root target, 01.13 module, bench build `10.00.81.84` gap; packages kept off-repo | ✅ downloaded/verified |
| [`firmware/zv900-ghidra-pass.md`](firmware/zv900-ghidra-pass.md) | Full offline Ghidra 12.2 pass over ZV900: 9 host ELFs + 132 Pigeon rootfs ELFs + 6 ARM raw images (147 programs, 139,550 functions), key SDR/DUSS/AMT/boot functions, raw load addresses; DSP `X164/X450/X451` unsupported | ✅ offline |
| [`firmware/zv300-firmware-matrix.md`](firmware/zv300-firmware-matrix.md) | ZV300 `0112`–`1300` SHA-256 catalog (`antirollback=0`), 12-dimension security audit (`otacerts` testkey, `/xbin/su`), `0900→1000` diff, downgrade routes | ✅ |
| [`firmware/decompilation-map.md`](firmware/decompilation-map.md) | ZV300 `0900` 601-ELF inventory (`335,189` functions), subsystem map, `wlm_cfg.json` & `disp_agent` glue | ✅ |

## 5. Sparrow2 CEVA-X DSP

| Document | Summary | Status |
|---|---|---|
| [DSP reference](dsp/README.md) | CEVA-X instructions, vector units, latency, memory, tooling and data tables | Third-party measurements and offline analysis |
| [N3 image verification](dsp/n3-live-verification.md) | N3 0900 image identity, G3 1600 comparison and G2 X164 spot check | N3 image read, offline analysis |
| [Sparrow2 and Pigeon comparison](sdr/sparrow2-dsp-vs-pigeon-ceva.md) | Earlier comparison of headers, padding and code words | Historical hypothesis |
