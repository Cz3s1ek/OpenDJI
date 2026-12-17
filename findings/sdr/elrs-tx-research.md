# ELRS transmit from the goggles — research report (Section A: internal radio, Section B: external ELRS module over USB-C)

**Scope & method.** Everything stated about the goggles hardware/firmware comes from this
repository's findings (`findings/`, `sdr/`, `mods/`, `docs/`); each claim carries a path.
Facts about ExpressLRS, CRSF, MSP, Betaflight and Semtech SX12xx silicon are **public
protocol/datasheet knowledge, not repo findings**, and are marked **[external]**. Nothing was
transmitted. The default hook build refuses TXDFE writes and `ODJI_TX_ENABLE=1` lifts that
guard (`sdr/s2_ap_hook.c`); no transmit path has been shown to radiate.

---

## Section A — Transmit from inside the goggles' own radio

### A.1 Can the Sparrow2 die (or the 1403 module) emit an ELRS-compatible 2.4 GHz link?

**No — for two independent reasons, either of which alone is sufficient.**

First, the hardware map. The goggles contain **two different radios**, and neither is a
LoRa modem:

| Radio | What it is (repo evidence) | Modulation |
|---|---|---|
| **Sparrow2 "C5" die** (`2ca3:1020`, USB 3.0, 11 interfaces; `findings/sdr/sparrow2-architecture.md` §1) | 5.8 GHz SDR/modem die: Cortex-M7 AP (FreeRTOS), CP (MAC/RRM), L1C (PHY ctrl), custom-ISA DSP, SCP (`findings/sdr/sparrow2-firmware-map.md` §1–3) | **OFDM** — the DSP image carries cellular-style OFDM PHY strings only (`PDSCH/RACH/BEACON sync (algo_sync_prsch_*)`, `BCH/RS decoding`, `MSG_L1_DSP_WIFI_DATA_CALC_REQ`, firmware-map §3.6). No LoRa/CSS/chirp modulator appears anywhere in the decrypted AP/CP/L1C/DSP/SCP string census (static). |
| **1403 module** (`ZV300_GFSK v48.00.07.47`, 88,128 B image; `findings/sdr/radio-control-and-telemetry.md` §5) | The separate **2.4 GHz control-link module**, driven over SPI (command counters `ping/activate/upgrade/up41…`) by `dji_gfsk_agent` (`0x0e03`/`0x6e`; `findings/firmware/decompilation-map.md`), with AP-side "GFSK glue" (`gls2rc/rc2gls`, firmware-map §3.1). Exact SPI master (E3T host vs die AP) is not pinned down in the repo — unverified. | **GFSK** with **AES-128/192/256-CCM + ECB** framing (S-box `@0x12a08`, T-tables verified) and DJI-proprietary `v1` framing (`APP_PAIR_STATE`, `APP_SLEEP_STATE`), plus Direct Test Mode (`Enter DTM mode.`, `DTM Fix Freq:%d`). |

ELRS on 2.4 GHz is **LoRa CSS (chirp spread spectrum)** on Semtech SX1276/SX1280-class
modems: chirp bandwidths of 125/250/500 kHz (SX1276) or 203.125–1625 kHz (SX1280), SF5–12,
with the CSS modulator in the SX12xx silicon **[external]**. CSS is a different modulator,
not a firmware mode: a GFSK radio (1403) or an OFDM PHY (Sparrow2 DSP) cannot synthesize
chirps, and no decrypted Sparrow2 image contains a CSS/LoRa modulator. So:

- **Sparrow2 cannot emit ELRS.** Its channel bandwidths are fixed OFDM numerologies —
  `bw_code` 0..7 → 3.84 / 7.68 / 15.36 / 30.72 / 61.44 / 122.88 MSPS, i.e. ~1.4–3, 5, 10,
  20, 40, 80 MHz channels (`findings/sdr/rxdfe-and-iq-streaming.md` §2, table `@0x47670`)
  — versus ELRS's sub-MHz chirp channels. The L1C band table does contain a 2.4 GHz row
  (band 1: 2400.5–2599.5 MHz, NF 1001–1200, 1 MHz step; `findings/sdr/sparrow2-firmware-map.md`
  §4), so the *synthesizer plan* covers 2.4 GHz, but every live-verified RF front end and
  antenna path (ANT2/ANT3 = RXDFE2/3 on N3; RX0..3 on G3) is 5.8 GHz
  (`findings/sdr/antenna-paths-and-combos.md`). Whether Sparrow2's RFIC/FEM/PA chain
  actually covers 2.4 GHz is **unverified** in this repo.
- **The 1403 cannot emit ELRS either.** GFSK ≠ CSS, and its framing is DJI-proprietary
  AES-CCM `v1` — an ELRS receiver would not parse it even if radiated (`radio-control-and-telemetry.md` §5).

Second, even ignoring modulation, **no internal transmit path has ever been shown to
radiate** in this repo: TXDFE (`0x52080000..0x5209ffff`) and the CP/TX release window
(`0x50013150..0x5001315f`) are refused by `is_write_forbidden()` in `sdr/s2_ap_hook.c`
(`0xe0000001`); an `ODJI_TX_ENABLE=1` build makes the TXDFE window writable but the CP/TX
release stays guarded; the CP owns TDD framing/airtime; FEM/PA enables are GPIO pins held
by `dji_sdrs_agent` and are not mapped to any public interface (`findings/sdr/tx-path.md`).

**What would be possible instead:**

1. **A custom GFSK protocol between two goggles**, using the two 1403 modules. Both ends
   already have a 2.4 GHz PA/FEM/antenna (DJI uses this link for RC). Caveats: TX/DTM
   functions are never exercised in this repo, the framing is DJI's, so this is a
   from-scratch protocol effort, not ELRS; and the 1403's documented
   interface is framed SPI commands + DTM — whether it exposes raw PA/baseband control is
   unverified.
2. **A custom OFDM link between two goggles on 5.8 GHz** via Sparrow2 TXDFE (4 TX paths
   mirror the 4 RX chains; descriptor builder at L1C `0x71018298`, TX DMA `0x52081000`).
   Same unverified chain: guard, CP-owned TDD, unmapped FEM GPIOs, power-limit
   `pwr.bin`. Wrong band and wrong modulation for ELRS regardless.
3. **Reusing "the same PA" with a different baseband** only if the 1403 exposes raw
   PA/modulation control — unverified (see above).

### A.2 Spare interfaces where a real LoRa modem (SX1262/SX1280, SPI) could be attached

Every bus visible in the repo, with occupancy. There are **no `.dts`/`.dtb` files in this
worktree** — device-tree evidence is from the live G3 census (`findings/sdr/sparrow2-g3-live-surface-scan.md`
§3, §5), so a full `/proc/device-tree` enumeration on-device remains an open experiment.

| Bus / interface | Evidence in repo | Occupied by | Plausibly free? |
|---|---|---|---|
| Host UART `/dev/ttyS1` @ 921600 8N1 | `findings/LEXICON.md` §6; `radio-control-and-telemetry.md` §1, §4 | Sparrow2 die: LK `] ` console at boot, one-way telemetry at runtime; owned by `dji_sdrs_agent` | **No** |
| Other host UARTs | `sprd-mtty` module present on G3 (g3-live-surface-scan §3) → more UARTs exist; count/nodes not documented | unknown | **Unverified** — likely yes, enumerate `/dev/ttyS*`, `/proc/device-tree/…/uart@…` |
| Host I2C | G3: `i2c-8` / `i2c-1 @ 0x26` = Pixelworks Iris6 (`findings/root-and-security/g3-root-and-comparison.md` §1); N3 has no Iris6 | Iris6 display processor (G3) | Other `i2c-N` buses unverified — enumerate on device |
| Host SPI | 1403 GFSK module sits on an SPI bus (SPI command counters in its fw; `dji_gfsk_agent`) | 1403 control module | Other SPI buses unverified |
| Host USB-C | Dual-role controller: `/sys/class/typec_usb_0/typec_usb/otg_state` = `3` live on G3 (`findings/root-and-security/n3-root-and-persistence.md`); stock gadget `2ca3:0020`, rooted `acm,adb` (`findings/protocol/otg-host-and-field-control.md`); idle-suspend writes `otg_state` via `dji_sys` (`ac103_usb0_into_suspend`), held by `tools/keep_awake.sh` | USB gadget (DUML/ADB/mass-storage) in device mode | **Host mode works** — third-party setups hang dongles off USB-C OTG (`findings/sdr/rejected-external-routes.md` R2) — but switching role **drops ADB/gadget** (same R2 note). This is the only interface with positive host-mode evidence |
| Internal xHCI bus `2-1` | Sparrow2 die enumerates there as `2ca3:1020` (sparrow2-architecture.md §1) | the radio die | No (internal) |
| `/dev/gps_dev` (N3) | `findings/LEXICON.md` §6 | GNSS (`dji_sys` `gnss_enable_loop`) | No |
| Input events `event0..3` (+`wheel`) | `findings/LEXICON.md` §6 | `dji_glasses` UI (`gpio_keys/ext_touch/ext_key/omc_keys/wheel`) | No |
| GPIOs | only `gpio0` (Sparrow2 reset) documented (`LEXICON.md` §6); FEM/reset/power pins are `dji_sdrs_agent`-owned (radio-control §1) | agent | Unverified which others exist |
| Radio-die SPI NOR | `spi`/`spi2` fastboot partitions, `platform/dji/lib/partition/spi_gpt_parser.c` (g3-live-surface-scan §7) | die's own flash | No |
| Radio-die internal SPI/RFFE | L1C2 `reg`/`spi`/`rffe` timing-queue engine (firmware-map §3.4) | internal RFIC control | No |
| Radio-die USB | DWC3 (`dev/usb_dwc/usb30_dwc*`) — internal to the die, host is the goggles | CherryUSB gadget on the internal bus | No |

**Conclusion:** no verified-free SPI/I2C/UART exists in the documented surface. The
plausibly free options are (a) **USB-C in host mode** (positive external evidence, at the
cost of the ADB/gadget role), and (b) **undocumented spare UARTs/I2C/SPI on the UNISOC
E3T host SoC** (kernel `5.4.123-rt59`, quad Cortex-A55; g3-live-surface-scan §3) — both
need an on-device enumeration experiment (§Experiments). Attaching an SX1262/SX1280 needs
one SPI + 2–3 GPIOs (NSS/BUSY/RESET, plus DIO1), or one UART if using a module that
exposes a UART bridge.

### A.3 What a transmit chain needs, and what exists for 2.4 GHz vs 5.8 GHz

| Chain element | 5.8 GHz (Sparrow2) — repo status | 2.4 GHz (1403 module) — repo status |
|---|---|---|
| PA / TX engine | TXDFE `0x52080000..0x5209ffff`, 4 TX paths (one per RX chain), TX DMA `0x52081000` (stride `0x3000`), descriptor builder L1C `0x71018298` (1,676 B, 13-bit fields × 4 antennas) — **static only**; writes refused by the default build guard (`0xe0000001`); nothing shown to radiate (`findings/sdr/tx-path.md` §2, `findings/sdr/sparrow2-firmware-map.md` §5) | Own PA inside the 1403 module (implied by DJI's own RC link); **DTM exists** (`DTM Fix Freq:%d`) but TX was never exercised; interface is framed SPI + AES-CCM (`radio-control-and-telemetry.md` §5) |
| FEM enable / antenna switch | GPIO pins held by `dji_sdrs_agent`; **not mapped to any public interface** (`tx-path.md` §2–3) | Inside the 1403 module; details not in repo — unverified |
| TDD timing / airtime | Owned by the **CP** (protocol core schedules TDD framing, channel occupancy, PA-enable timing); TXDFE writes from an idle CP have "no defined effect" (`tx-path.md` §3) | Owned by the 1403 firmware / `dji_gfsk_agent`; DJI's own TDD scheme; not documented — unverified |
| Per-unit calibration | `pwr.bin` = 15 × 8192 signed-int8 **EIRP limit** tables at `0x73000000` (5 distinct groups across 9 module variants — *not* per-unit; `firmware-map` §6). True per-unit cal lives in `amt.bin` (428,128 B) / `rf_nvram.bin` (10,336 B) / `cp_nvram.bin` in the `cali` partition, loaded by CP at boot; whether the AP can re-point the TX path at them without CP cooperation is **not established** (`tx-path.md` §3; g3-live-surface-scan §2, §4) | Per-unit cal inside the 1403's own NVRAM — not in repo, unverified |
| Frequency coverage | Band table rows: 5.1/5.3/5.47/5.8/5.9 GHz verified live (Band 4 expanded 5470.5–5969.5 MHz); **band 1 = 2.4 GHz row exists but no verified 2.4 GHz RF path** (`firmware-map` §4; `rxdfe-and-iq-streaming.md` §3) | 2.4 GHz by design (WLM advertises `freq_band_2_4G`; `radio-control-and-telemetry.md` §3) |

---

## Section B — ELRS through an external module driven by the goggles as USB host

### B.4 Concrete path: goggles USB-C (host) → USB-UART → ELRS TX module (CRSF @ 420000 8N1)

**1. Type-C as host + VBUS.** What must be true, and what the repo already shows:

- The goggles' Type-C controller is **dual-role**: the node
  `/sys/class/typec_usb_0/typec_usb/otg_state` exists and reads `3` while ADB is alive on
  G3 (`n3-root-and-persistence.md`); `dji_sys` suspends the port by writing this sysfs
  node on ~5 min GUI idle (`ac103_usb0_into_suspend`), and `tools/keep_awake.sh` holds it.
- **Host mode is positively evidenced**: third-party `goggles3-analog` setups hung USB
  dongles off the goggles' USB-C OTG — the repo records this as the reason route R2 was
  rejected ("hanging an external dongle off USB-C OTG **(which also drops ADB)**",
  `rejected-external-routes.md`). So role-switching to host works on retail units.
- **Conflict to design around:** the same controller runs the gadget composition
  (`2ca3:0020` stock RNDIS+mass-storage+DUML; `acm,adb` when rooted —
  `otg-host-and-field-control.md` §2). In host mode the goggles cannot simultaneously be
  an ADB device, so the goggles-side CRSF client must run as a resident process (mod
  loader / `perma_root` boot hook), not over ADB, while hosting.
- **VBUS sourcing by the goggles is UNVERIFIED.** The VBUS/TCPM analysis in
  `otg-host-and-field-control.md` §1 is about the *Orange Pi's* port (`fc000000.usb`,
  `vbus5v0_typec` regulator), not the goggles'. Whether the goggles can source 5 V on
  VBUS (vs. only accepting it) is not recorded anywhere in this repo. If it cannot, use
  a self-powered USB hub or a Y-cable with external 5 V — that also sidesteps the
  question.

**2. Module detection / CDC-ACM availability.** The goggles kernel is
`5.4.123-rt59-… PREEMPT_RT` on Android (g3-live-surface-scan §3), and **`dmesg`/`klogctl`
are denied even to root `su` on G3** (g3-live-surface-scan §5), so detection must be
driver-node-based, not log-based. Whether `cdc_acm` / `ftdi_sio` / `cp210x` / `ch341`
are built in is **unverified** — check `ls /sys/bus/usb/drivers/` and, after plugging a
CP2102/FT232/CH340 adapter, for `/dev/ttyACM*` / `/dev/ttyUSB*` and
`/sys/bus/usb-serial/drivers/*`. **Driverless fallback that needs no kernel driver:**
claim a vendor-specific bulk device via raw `usbfs` ioctls from a root process — the
exact pattern this repo already uses (`sdr/die-usb/die_probe.c` does raw
`USBDEVFS_*` ioctls on a dwc3 controller), so a tiny custom USB device (e.g. RP2040
presenting vendor bulk endpoints carrying CRSF bytes) works without any serial driver.

**3. Bringing CRSF up.** CRSF is frame-based with no login handshake **[external]**: frame
= `[address 0xC8][length][type][payload…][CRC-8, poly 0xD5]`. Open the UART at
**420000 baud 8N1** (ELRS link rate) and stream `CRSF_FRAMETYPE_RC_CHANNELS_PACKED`
(`0x16`, 22-byte payload = 16 channels × 11 bit, values 172…1811, center 992) at the
chosen packet rate; on the first valid channel frames the TX module begins RF transmission
and starts returning telemetry frames (link statistics `0x14`, device ping/info
`0x28`/`0x29`, battery `0x08`, attitude `0x1E`, MSP responses `0x7B`).

### B.5 CRSF passthrough to Betaflight (MSP over CRSF)

ELRS forwards raw CRSF frames over the air in its telemetry channel, and Betaflight
exposes settings through **MSP-over-CRSF ("CRSF passthrough")** **[external]**:

- Frame types: **`0x7A` MSP_REQ** (radio → FC), **`0x7B` MSP_RESP** (FC → radio),
  **`0x7C` MSP_WRITE**. Payload = `[destination][origin][MSP bytes…]`, with
  destination `0xC8` = flight controller, origin `0xEA` = radio transmitter; the frame
  header address is also `0xC8` for frames sent to the FC.
- The MSP bytes are standard MSP (v1: `[len][cmd][data][crc8]`; or MSPv2 with the `0xFB`
  header). On Betaflight 4.x, settings are read/written with MSPv2 commands
  (SET/GET per parameter); responses longer than one CRSF payload are **chunked across
  multiple `0x7B` frames** by ELRS.
- A goggles-side client therefore needs: CRSF TX/RX with CRC-8 (0xD5); send `0x7A`/`0x7C`
  to the module over the UART; match `0x7B` responses by MSP command byte; reassemble
  chunks; and render the result in the existing on-device UI surface (`mods/menu-inject`,
  `mods/overlay-panel`, `mods/analog-menu` already provide the display machinery).
  Bench flow: goggles daemon → USB-UART → ELRS module → (bench, no flight) → ELRS RX →
  Betaflight SITL, verifying MSP read/write before any air use.

### B.6 Head tracking / motion control from the goggles' IMU

**Repo status:** the goggles' IMU is **not documented anywhere in this repo** — the only
input devices in the findings are `event0..3` (`gpio_keys`/`ext_touch`/`ext_key`/
`omc_keys`) plus `wheel` (`findings/LEXICON.md` §6; `g3-root-and-comparison.md` §1), and
no `/dev/iio:*` or DT sensor node appears in any finding. The "100 Hz IMU" is therefore
**unverified here** (first experiment below). The channel-driving design itself
**[external CRSF/Betaflight knowledge]**:

- Sample the IMU at 100 Hz → orientation (complementary/Madgwick filter) → Euler
  pitch/yaw → CRSF channels: **CH2 (pitch) ← head pitch, CH1 (roll) ← head yaw/roll**.
  In Betaflight **ANGLE mode the stick position is the angle target**, so map head angle
  linearly onto the channel span: CRSF 11-bit values 172…1811, center 992;
  `channel = 992 + (head_deg / max_deg) * 819`, with `max_deg` from BF's `angle` mode max
  angle (e.g. 45–80°).
- **Deadband:** ±2–3° around center → 992, with hysteresis so a centered head does not
  jitter.
- **Slew limiting:** cap per-frame delta (10 ms at 100 Hz), e.g. ≤ 15–30 counts/frame
  (~20–40°/s), plus an EMA low-pass (α ≈ 0.2–0.3) — head moves must never step the
  channel.
- **Re-centering:** on a goggles button event (`omc`/`wheel` via `gui_input.json`), snap
  the reference so current head pose = 992.
- **Failsafe:** if the IMU stream stalls > 100 ms, or CRSF TX stops, drive all channels
  to center (992) and keep streaming; if the UART/link dies entirely, stop sending `0x16`
  frames so the ELRS receiver's own failsafe engages (~1 s); optionally dedicate
  CH5/AUX1 to arm and CH14/15/16 (AUX10/11/12) to head-track enable/rate as aux switches.
  Monitor LQ/RSSI from link-statistics frames (`0x14`).
- Note: Betaflight's native "head tracking" input is a UART on the FC; here we fold head
  motion into the stick channels, which is the route that works in ANGLE/HORIZON mode
  without FC-side head-tracker configuration.

---

## Verified vs unverified

| Claim | Status | Evidence |
|---|---|---|
| Sparrow2 = 5.8 GHz SDR die, `2ca3:1020`, cores AP/CP/L1C/DSP/SCP | ✅ live | `findings/sdr/sparrow2-architecture.md`, `sparrow2-firmware-map.md` |
| Sparrow2 PHY is OFDM; channel BW 3.84–122.88 MSPS (bw_code 0..7); no CSS/LoRa modulator in image census | ✅ live RX / ⚠️ static (strings) | `rxdfe-and-iq-streaming.md` §2; `sparrow2-firmware-map.md` §3.6 |
| L1C band table has a 2.4 GHz row (2400.5–2599.5 MHz) | ⚠️ static (decoded table) | `sparrow2-firmware-map.md` §4 |
| All verified antennas/RX chains are 5.8 GHz (ANT2/ANT3; G3 RX0..3) | ✅ live | `antenna-paths-and-combos.md` |
| TXDFE exists (`0x52080000..0x5209ffff`, 4 paths, TX DMA `0x52081000`); writes guarded; nothing radiated | ⚠️ static + guard verified live | `tx-path.md`; `sdr/s2_ap_hook.c` |
| CP owns TDD/airtime; FEM/PA enables are `dji_sdrs_agent` GPIOs, unmapped; `pwr.bin` = EIRP limit tables only; per-unit cal in `cali` (`amt.bin`/`rf_nvram.bin`) | ⚠️ static | `tx-path.md` §3; `sparrow2-firmware-map.md` §6; `sparrow2-g3-live-surface-scan.md` §2 |
| 1403 = separate 2.4 GHz GFSK module, AES-CCM, DTM, SPI command interface, driven by `dji_gfsk_agent` `0x0e03` | ⚠️ static (fw RE) + live DUML id | `radio-control-and-telemetry.md` §5; `decompilation-map.md` |
| Which chip is the SPI master of the 1403 (E3T vs die AP) | ❌ unverified | — |
| Goggles USB-C is dual-role; host mode works with external dongles but drops ADB | ✅ (node live on G3) / ⚠️ (dongle setups are third-party reports) | `n3-root-and-persistence.md`; `rejected-external-routes.md` R2 |
| Goggles can source VBUS on USB-C | ❌ unverified | repo's VBUS analysis is the Orange Pi's (`otg-host-and-field-control.md` §1) |
| CDC-ACM / ftdi_sio / cp210x / ch341 drivers in goggles kernel 5.4.123-rt59 | ❌ unverified (dmesg denied to root on G3) | `sparrow2-g3-live-surface-scan.md` §3, §5 |
| Raw usbfs claim of vendor-bulk devices works from a root process | ✅ pattern proven on dwc3 (host side) | `sdr/die-usb/die_probe.c` |
| Host SoC = UNISOC quad-A55; `sprd-mtty` present → spare UARTs likely; spare I2C/SPI buses exist | ⚠️ (module list live; bus inventory unverified) | `sparrow2-g3-live-surface-scan.md` §3 |
| No `.dts`/`.dtb` in repo; full DT enumeration pending | ✅ (absence) | worktree grep |
| Goggles IMU (100 Hz quaternion) and its transport | ✅ documented, live-proven end to end | `tools/headtrack/README.md`; `findings/mods-and-ui/vr-screenspace-and-head-tracking.md` |
| ELRS = LoRa CSS on SX1276/SX1280; CRSF frame format, 0x16/0x14/0x28/0x7A/0x7B/0x7C, 420000 8N1, 11-bit 172..1811; MSP-over-CRSF passthrough; BF ANGLE stick→angle mapping | 📖 external protocol/datasheet knowledge, not repo-verified | marked [external] above |

## Cheapest experiments to settle the open questions

1. **CDC-ACM check (minutes, ~$3):** on the rooted goggles, `ls /sys/bus/usb/drivers/`;
   plug a CP2102/FT232/CH340 USB-UART into USB-C (self-powered hub if VBUS is in doubt);
   check for `/dev/ttyACM*`/`/dev/ttyUSB*`. Settles B.4 detection without any soldering.
2. **VBUS check (minutes, $5 breakout):** Type-C breakout, measure VBUS with the goggles in
   host mode; also read `/sys/class/typec/port0*/power_role` and
   `/sys/class/power_supply/*/type`. Settles whether the goggles source 5 V.
3. **Bus census (minutes, on-device ADB root):** `find /proc/device-tree` for
   `uart@`/`i2c@`/`spi@`/`iio`/`inv*`/`bmi*`/`lsm*` nodes; `ls /dev/iio:device*`,
   `/dev/ttyS*`, `/dev/i2c-*`, `/dev/spidev*`. Settles A.2 (spare SPI/I2C/UART) and B.6
   (IMU node) in one pass.
4. **SX1262 loopback, no PA (hours, ~$8 module):** wire an SX1262 module to any confirmed
   spare SPI+UART/GPIO, read silicon-version reg `0x42`; no TX. Proves the attach point
   before any radio work.
5. **CRSF bench loopback (hours, ~$15 ELRS module + USB-UART):** goggles-side script (or
   host script first) → USB-UART → ELRS module on the bench; confirm it accepts `0x16`
   frames at 420000 8N1 and answers `0x28`/`0x29`/`0x14`; then MSP `0x7A`→`0x7B` against a
   Betaflight SITL FC. Settles B.4/B.5 end to end with zero RF.
6. **IMU→channel bench validation (hours):** log the IMU at 100 Hz, run the
   scale/deadband/slew/failsafe mapping from B.6, feed CRSF into SITL in ANGLE mode, verify
   the craft follows head motion smoothly and fails safe on stream loss. No flight needed.
7. **Internal-radio route (research only):** the repo already documents the
   `ODJI_TX_ENABLE=1` build; the open links are CP cooperation for TDD, the FEM GPIO map
   in `dji_sdrs_agent`, and `pwr.bin` re-pointing (`tx-path.md` §3). Even if all were
   solved, the result is DJI-OFDM on 5.8 GHz or GFSK on 2.4 GHz — **not ELRS-compatible**
   (A.1), so this route cannot answer the ELRS question regardless.

## Sources (this worktree)

`findings/sdr/sparrow2-architecture.md` · `sparrow2-firmware-map.md` · `sparrow2-g3-live-surface-scan.md` · `rxdfe-and-iq-streaming.md` · `tx-path.md` · `radio-control-and-telemetry.md` · `antenna-paths-and-combos.md` · `rejected-external-routes.md` · `findings/protocol/otg-host-and-field-control.md` · `findings/protocol/duml-and-duss.md` · `findings/protocol/duml-commands-reference.md` · `findings/root-and-security/g3-root-and-comparison.md` · `n3-root-and-persistence.md` · `findings/firmware/decompilation-map.md` · `findings/LEXICON.md` · `findings/FINDINGS_LOG.md` · `docs/reference/odji-sensor-api.md` · `sdr/s2_ap_hook.c` · `sdr/die-usb/die_probe.c` · `tools/keep_awake.sh` · `mods/mods/hdvt-channel/README.md`
