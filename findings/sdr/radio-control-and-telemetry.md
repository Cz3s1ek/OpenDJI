# Radio Control Surface, `dji_sdrs_agent`, WLM, Telemetry & GFSK (1403)

## Temperature and battery provenance

Source review, 18 December 2026. [OpenDJI's daemon](../../sdr/s2_sdr_daemon.c)
reads `thermal_zone0/temp` and substitutes 42 °C on read failure or an
out-of-range result. The [menu](../../mods/mods/analog-menu/analog_menu.c)
displays that number without a validity flag. A flat 42 °C trace is
ambiguous and must be excluded from thermal qualification without raw data.

The [external settings implementation](https://github.com/tinkerglass-org/tinkerglass/blob/15b351fdea266b165b106f8e7b87a1a9f24db115/docs/architecture.md)
reads the median of active SoC monitor channels in millidegrees and
suppresses the value when the monitor is stopped. Keep this read-only.
The [battery report](https://github.com/tinkerglass-org/tinkerglass/blob/90f9dfc94f486417ef50e165d5603a19f1b03ce4/docs/architecture.md) provides `real_soc`,
`bat_on_charge` and pack temperature. Keep pack and SoC temperatures
separate. Before changing the daemon, verify channel availability, units,
sample age and missing-data behavior per build. Preserve an explicit
unknown state through the status file and UI.

[Jump to radio service observations](#radio-service-observations)

Covers the stock control plane surrounding Sparrow2 on N3/G3: `dji_sdrs_agent`, `hdvt_gnd`, `dji_wlm`, `/dev/ttyS1` runtime telemetry, `S2Whole` logs, and the GFSK `1403` module.

---

## 1. `dji_sdrs_agent` (`0x0e04` / wire `0x8e`) & `hdvt_gnd` (`0x0e00` / wire `0x0e`)

**Confirmed live & statically:**
- **DUML addressing:** Machine `0x0e` (`vt_gnd`) represents the Sparrow2 die and its AP proxies:
  - `0x0e00` (`packid 0x0e`): **`hdvt_gnd`** (the die itself). Replies `00/01` → `zv300_gls rc Ver`, `00/ff` → build `2025-04-15|21:28:56`.
  - `0x0e03` (`packid 0x6e`): **`dji_gfsk_agent`**.
  - `0x0e04` (`packid 0x8e`): **`dji_sdrs_agent`**. Directly addressable from PC on `0x8e` (`00/00` ping, `00/01` version, `00/ff` build, `06/79` 402 B fw table, `06/76` opts 0–2, and param-manager `set 0x03`/`0x01`).
  - `0x0e07` (`packid 0xee`): **`dji_wlm`** (Wireless Link Manager).
- **`dji_sdrs_agent` ownership:** Owns `/dev/ttyS1` @ 921600, `/dev/bulk_usb` (via `usbpri_host_*`), GPIO reset/power/FEM pins, and `bootctrl` (flashing the 12 images via `brload` + `fastboot`).
  - `sa_reset_pin_init` (`0x00132e70`) and `sa_reset_modem` (`0x00133240`, 11 ms pulse) reset the die on initial agent bringup, though `sa_bootctrl_task_entry` skips re-flashing an already-booted `2ca3:1020` die if `dji.sdrs_agent_service_startup=1`.
  - Has **no** IQ/FFT/spectrum commands.
- **PC → die relay chain:**
  `gadget /dev/usb-ffs/bulk` → `usbpri_slave_*` → `libduml_frwk` parser → `duss_mb_find_route_item` → `dji_sdrs_agent` (`0x0e04`) → `usbpri_host_send` → `/dev/bulk_usb` → die (`0x0e`).

---

## 2. Die `set 0x09` & Factory Console (`09/55`) Surface

Live probes on N3 (`fw 0900`) and G3 (`fw 1400`) via USB MI4 (`0x2a → 0x0e`) and `duss_event_shell` (`0/0x89` `msg_send` from `0x1c01`/`0x0e04`):

| Command | Behavior (Unlinked) | Behavior (O4 Linked) | Notes |
|---|---|---|---|
| `09/45` | `01 00 02 00 00 00 00 00 00 00` | `01 00 02 2a 03 00 00 00 00 00` | Radio/link status (`b3=0x2a` ch 42, `b4=0x03` 5.8G) |
| `09/a4` | `00 00` | `00 00` or `00 01` | Link/audience flag (`handleGndWatchModeConfig`) |
| `09/2c` | `"Sparrow"` (`f05`) / `1` (`f06`) | `"Sparrow"` (`f05`) / `1` (`f06`) | TM protocol (`54 4D 19 <field> 00 00 00 00`) |
| `09/55 0002` | `00 01 07` (`Search`) | Live CP state | Auto-test CP state (`00` Idle .. `0a` L1C_ERR) |
| `09/55 00640018 <cmd>` | Silent (`0x2a`) / `-1002` (`msg_send`) | Silent / `-1002` | Factory console gated inside the die beyond transport/source |
| `09/0d` | Silent | Ack `00` (UI-mode dependent on N3) | **Parallel surface:** acked by die, **ignored by stock UI** (`HdvtManager::modemSetChannel` via UI is authoritative) |
| `09/21`, `09/1b`, `09/40` | Silent from host | Silent from host | VT config, channel list (`65 B`), per-channel stats — internal MB only |
| `09/a5`, `09/a7` | Ack `00` | Ack `00` | Watch-mode scan/select; does not tune N3 channel |

- **G3 vs N3:** G3 (`fw 1400`) answers 11 IDs in empty `set 0x09` sweep (`00, 09, 0d, 15, 1a, 2f, 39, 5c, 27, 28, 45`), N3 answers 16 (`00, 09, 15, 1a, 27, 28, 2f, 45, 80, 94, a4, a5, a7, b8, ec, ee`). Both share identical `09/45`, `09/2c`, `09/0d` gating, and silent `09/55 00640018`.
- **Sender allowlist on die:** Only `0x0a` / `0x2a` from PC receive replies; `0x1c`/`0x2e`/`0x3c`/`0x6e`/`0xee` are ignored.

---

## 3. WLM (`dji_wlm`, `0x0e07` / `0xee`) — Why AP-Side Band Control Failed

- Ability negotiation (`0x5141`) logs named band fields (`freq_band_2_4G`, `freq_band_5_8G`, `freq_band_5_2G`, `freq_band_sub2g`, `freq_band_ham`, `band_width_0_5M..80M`) and confirmed `5.8G=1`, `5.2G=1`, `10/20M=1` with a linked drone.
- **No manual frequency control via WLM (negative finding 2026-12-01):** `manual_select_freq`/`manual_select_band` are read-only peer capability fields (zero setters in any binary). `wlm_lk_ctrl_set_sdr_param` (`0x20b200`) derives the band from Wi-Fi mode (`0x900ec`), not arbitrary MHz values.
- `wlm_test.cfg.json` property override does not enable `data_fwd`/`enable_dls` in `dji_wlm`.
- **Note on `wlm_ds_common_dump`:** The logged `freq` field is actually `recv_cnt`, and `bitrate` is `recv_bytes << 3` (log format bug in `0x19dbd0`).

---

## 4. Runtime Telemetry (`/dev/ttyS1` & `S2Whole`)

- **Runtime `/dev/ttyS1` (after AP boot):** One-way die → AP plain-text stream (`921600 8N1`), split by `<seconds.millis>` timestamps (`uart_log_store`). Carries `cp_role`/`cp state`/`sdr state`/`ssfn`, `<sdrap>[t=...]` (`ext_fc` pitch/roll/yaw, `temperature`, `link_state`), `[static][capture]` internal MB traffic, and `gfsk` stats. State transitions observed: `linked (7/6) -> transient (8/6) -> unlinked (2/4)`.
- **`S2Whole` (`iface 7`, `s2_da`):** Binary telemetry framed with magic `u16 0x64f6` + `0xB480` marker + opcode + `payload_len`. Contains 64 opcodes (~1.4M records/100 MB, e.g., `0x1020`, `0x103a`, `0x1005/07/09/0b` quad). **No raw I/Q or frequency field** (low entropy `0.5–2.1`; `{240, 480}` / `{512, 576, 640, 192}` correlate with link bandwidth).
- **`sdr_dump` (`iface 6`, `s2_sdrdump`):** Driven by `logsave_fastdump.c` / `fault_dump` (device-initiated crash dump with `` `~!@#$^&Dump Data: `` framing), explaining why blind host OUT writes time out (`ETIMEDOUT`).

---

## 5. GFSK Module `1403` (`ZV300_GFSK v48.00.07.47`)

Static RE of `zv300_1403_v48.00.07.47_20260113.pro.fw.sig` (`88,128 B`, IM\*H `PRAK` plaintext, XIP flat at `0x260`, SP `0x20006000`):
- **Capabilities:** SPI command counters (`ping`, `activate`, `upgrade`, `up41`, `up42`, `up4F`, `up81..85`), Direct Test Mode (`Enter DTM mode.`, `DTM Fix Freq:%d`), `AES-128/192/256-CCM` + `ECB` (S-box `@0x12a08`, T-tables `@0x12b08..0x13b08` mathematically verified), and `v1` framing (`APP_PAIR_STATE`, `APP_SLEEP_STATE`).
- **Refuted claims (adversarial review):**
  - The `"KEY:%02x...IV:%02x..."` string at `0x12828` is **dead data with zero xrefs** — it does not print cleartext keys.
  - Contains zero CVBS/FM/NTSC/PAL/IQ strings — `1403` is a 2.4 GHz GFSK link, not an analog video path. Its `APP_PAIR_STATE`/`APP_SLEEP_STATE` framing points at app pairing, **not** at the RC path (see §5.1).
- **Safety:** DTM / TX functions are never exercised (receive-only policy).

### 5.1 It keeps transmitting in analog mode

A user-supplied SpectrumV6 capture (centre 2440.808 MHz, span 244.8 MHz, 2.4 GHz
band) taken while the goggles were decoding analog shows two strong carriers at
about **2460 and 2472 MHz, −25 dBm**, plus a broad hump near 2415–2425 MHz. On
the same unit in that state:

- `settings get global wifi_on` and `bluetooth_on` return nothing, and no WiFi,
  Bluetooth, `wpa_supplicant`, `hostapd` or `dji_*` process exists — the whole
  user space is `init`, `logd`, `vold`, `netd`, five `usb_bulk_raw`, `adbd` and
  our daemon.
- So the emission is **not** Android WiFi/BT and not our SDR: it is the `1403`
  GFSK control link, which runs on its own MCU over SPI and is independent of
  the AP takeover and of the Android stack.

Two consequences worth keeping straight:

- **It is not the RC link.** With a normal analog setup the RC is a third-party
  transmitter (RadioMaster/ELRS and similar) talking directly to the aircraft's
  receiver; the goggles are not in that path at all. The earlier note in this
  section that called `1403` the "RC/telemetry path" was wrong. What the goggles
  emit on 2.4 GHz is their **own** link — most plausibly the app/pairing channel
  (`APP_PAIR_STATE`), or leftover HDVT/O4 link maintenance. Which of the two is
  not established.
- That makes it pure overhead in analog mode and a candidate to disable: it has
  `activate`/`APP_SLEEP_STATE` states, so a sleep command exists in principle.
  Nothing here was transmitted or changed.
- It remains a *candidate* owner of the **507 ms L1C2 slot cycle**
  (`analog-receive-cycle.md` §5), but a weaker one than stated before: a 50 ×
  10.13 ms schedule would explain the period, yet nothing ties that schedule to
  the 2.4 GHz MCU. Correlating 1403 SPI traffic with the slot counters would
  settle it.

Not established: whether any 2.4 GHz harmonic or intermodulation product lands in
the 5.8 GHz passband, whether the bursts perturb the analog AGC, and whether the
sleep state is reachable from the AP side without the stock agent.

### 5.2 Attempting to turn it off (2026-12-12, N3)

First, the Android side is ruled out completely: `/sys/class/net` contains only
`lo` and `rndis0`, there are no SDIO devices, no `/sys/class/ieee80211` and no
`/sys/class/bluetooth`. The SoC's WiFi/BT combo is not even enumerated, so the
emission cannot come from the Android stack.

The die reports the link as active before and after every attempt:

```
09/45 -> 01 00 02 00 00 00 00 00 00 00
```

Commands tried against the die (`0x0e`) and the goggles target (`0x1b`), each
followed by a fresh `09/45` read:

| Command | Payload | Reply | Link status after |
|---|---|---|---|
| `0x00/0x36` deactivate_device → `0x1b` | `01` | none | unchanged |
| `0x00/0x36` deactivate_device → `0x0e` | `01` | none | unchanged |
| `0x09/0x0d` channel select → `0x0e` | `0000` | none | unchanged |
| `0x09/0x0d` channel select → `0x0e` | `ffff` | none | unchanged |
| `0x00/0x8d` sleep negotiate → `0x0e` | `01` | none | unchanged |

**We could not turn it off from the exposed surface.** The die answers the
`09/45` query but ignores these writes, so the 2.4 GHz link is driven either by
a path we have not mapped (the die→`1403` SPI command set: `activate`,
`up41/42/4F`, `up81..85`) or by the stock UI. Nothing was transmitted, and the
goggles stayed reachable throughout.

**The decisive test is still RF, not software:** power the goggles off and
re-measure the same span. If the carriers at 2460/2472 MHz persist, they are not
the goggles at all but a nearby O4 air unit or RC — which would also explain the
−25 dBm level. Until that is done, "the goggles keep transmitting" is an
inference, not a measurement.

Why this matters for the analog stack and for Tinkerglass: if the link is the
goggles', it is a permanent battery and self-interference cost in a mode that
does not use it, and the only clean fix is a die-side command we have not found. The next cheap
test is to log the GFSK burst timing (or the 1403 SPI traffic) alongside the
analog stream and correlate it with the 507 ms cycle and with periodic artifacts.


### 5.3 The RF power pins are reachable from userspace

`etc/dji.json` gives `sdrs_agent_service.configuration`:

| Pin | Group/port/index | GPIO | Effect of writing 0 |
|---|---|---|---|
| `sys_power_pin` | 3/0/0 | **96** (`f8039000.gpio3`, already `out`, value 1) | the Sparrow2 AP disappears from USB (`2ca3:1020` gone); setting it back to 1 does **not** restore it — a full `s2_ap_bringup.py` is required |
| `fem_power_pin` | 3/0/3 | **99** (`out`, value 1 after export) | the AP survives; this is the safe lever for a front-end on/off test |

Both are reachable through `/sys/class/gpio`, so a test does not need the agent.
The map matches the G3 values in `sdrs-agent-surface.md` §1, so it is the same
configuration on N3.

**Not measured:** whether either pin changes the 2.4 GHz emission. That needs a
receiver at 2.4 GHz, which we do not have locally. The designed test is a blink:
toggle GPIO 99 every few seconds while an external analyzer watches the
2460/2472 MHz carriers. If they blink with the pin, the emission is the SDR
front end; if they do not, it is a clock/LO inside the AP or another device
entirely. `sys_power_pin` must not be used for this: it takes the AP down and
costs a bring-up each cycle.

### 5.4 Separating relay names from measured 2.4 GHz signals

The agent references two roles. The earlier hypothesis placed both behind
one USB hub. The inventory below limits that inference.

- **Sparrow (S1)** — the 5.8 GHz SDR, i.e. the `2ca3:1020` AP this project hooks.
- **Pigeon (P1)** — a candidate second module with **USB CDC** support (`/sys/class/tty/ttyACM%d`),
  with its own power, reset and shutdown calls in the agent
  (`sa_relay_shutdown_pigeon`, `sa_relay_reset_pigeon`, "request power off/reset/on
  modem", "hold/release modem") and a tie-in to WLM, the Wi-Fi Link Manager.

**Reassessment, 18 December 2026.** Removing the AP from USB in §5.3
does not identify the emitter. Separate the relay's Pigeon label from the
[2.4 GHz remote-control module](https://github.com/tinkerglass-org/tinkerglass/blob/90f9dfc94f486417ef50e165d5603a19f1b03ce4/docs/safety.md) (nRF52810,
`dji_gfsk_agent`) and the 1403 evidence above. The [G3 module notes](https://github.com/tinkerglass-org/tinkerglass-mod-analog/blob/8f1d34b22454f5da540c87a46fb7d7d121500d7b/README.md)
associate clock retention with sleep and report loss of elapsed time under
reset. RF silence was measured under reset only. The identity of each
spectral feature on N3 remains unresolved. The earlier Pigeon attribution
was a hypothesis based on the relay strings and GPIO observation.

**Correction (2026-12-12).** The CDC half is not observed on the unit: there is
no `/dev/ttyACM*` and no second CDC USB device (only `2ca3:1020`, `2ca3:0040`,
`18d1:d00d`); the agent's `sdrs_dev_ttyacm.c` parser is unused, and
`/vendor/modem_firmware/pigeon/` (referenced by `modem_ddr_load.sh`) does not
exist on N3 — only `sparrow2/`. What the agent calls the modem/P1 is a DUML peer
at `0x0904`, and the relay function that "requests power off modem" never runs on
stock. §5.5–§5.8 replace the "no exposed CLI" conclusion.

### 5.5 What actually turns Pigeon off

All three paths were read out of the **exact binaries on the unit**, not a nearby
build. Live md5s match the `zv300-0900` archive byte for byte:
`dji_sdrs_agent` `98d906c6…`, `dji_sys` `f0e655ad…`, `dji_wlm` `8aea788d…`,
`dji_gfsk_agent` `28c0eb14…`, `libduml_frwk.so` `050be893…`, `duss_shell`
`43cf4e8f…`, `/system/etc/dji.json` `1ff446f3…` (build `29024`). ✅

| Path | Trigger | Frame / action | Runs on stock N3? |
|---|---|---|---|
| `sa_relay_try_open()` → `sa_relay_shutdown_pigeon()` | agent started with `-r` | `0x00/0x0B`, dst `0x0904`, len 2, `{0,2}` | **No** |
| `sa_event_wlm_pwr_ctrl_set()` | WLM power policy | `0x51/0x1D`, dst `0x0e04`, len 54, level at data[4] | yes — pins only |
| `sys_platform_e1e_*_reset()` in `dji_sys` | reboot / power-off | `0x00/0x0B`, dst `0x0904`, len 14 | at power-off |

Pins are unchanged: `sa_power_off_modem()` drives `sys_power_pin` (GPIO 96) and
`fem_power_pin` (GPIO 99) low; `sa_hold_modem_reset()` drives the shared
`reset_pin` (GPIO 0) low ("hold P1/S1 reset pin"). Measured: GPIO 0 low removes
`2ca3:1020` and releasing it does not bring the AP back, so it is shared with
Sparrow2.

**The relay path never runs.** `sa_init` calls `sa_relay_init()` only when the
`-r` byte is set (`__ptr[2] == 1`, from `getopt("brxh")`), and the relay branch
`goto`s past the modem bring-up and NVRAM init. The device proves the branch
taken: the boot kmsg shows `brload /vendor/modem_firmware/sparrow2/bootarea.img`
at `1.86 s`, and the relay branch skips that. On top of that,
`sa_relay_dev_init()` requires a `relay` object under
`sdrs_agent_service.configuration`, which is absent from `dji.json` on both
`0900` and `1000` — so even with `-r` it would fail with "Can't find relay
domain!" at level 1. No line in any of the five `/blackbox/system/system.log*`
files contains "relay" at all. ✅

**What does run** is the WLM path. `wlm_power_ctrl_set_sdrs_agent_v2()`
(`dji_wlm` vaddr `0x12a230`) builds `0x51/0x1D`, 54 bytes, dst from
`common/sdrs_agent_host_id` (`wlm_cfg.json` = `0x0e04`), attrib `0x40`, level at
data[4]. `sa_event_wlm_pwr_ctrl_set` (`dji_sdrs_agent` vaddr `0x12fd50`) rejects
any length other than `0x36`, maps level 0–6 through a 7-column state table, and
on level 2 sends the modem reboot **only if** `reboot_host` parsed from config is
non-zero (`state+0x5e`); `dji.json` has no `reboot_host` for
`sdrs_agent_service`, so on N3 it goes straight to `sa_hold_modem_reset()` +
`sa_power_off_modem()`. Level 1 is power-on + release reset. ✅

At goggles power-off, `dji_sys` does the soft reboot itself (5.6).

### 5.6 The `0x0049xx` word: destination host + attrib

It is **not one field**. The compiler emits a single 32-bit constant at message
offset `+0x06`, which the framework splits into two `u16`s. Message ids pack the
DUML pair little-endian (low 16 = cmd_id, high 16 = cmd_set), so the frames here
are `0x00/0x0B`, `0x09/0xFB`, `0x51/0x0F` and `0x51/0x1D`:

```
+0x00  msg_id       0x0000000B   (0x00/0x0B reboot-device)
+0x04  dst_machine  0
+0x06  dst_host     0x0900 | 0x0904 | 0x0907
+0x08  attrib       0x0040       (ack wanted)
+0x0c  seq
+0x10  len
+0x14  data
```

Evidence at instruction level. `sa_relay_shutdown_pigeon` (vaddr `0x2d110`,
file `0x2c110`) at file `0x2c1ac`:

```
2d1ac: mov  w8, #0xb
2d1b0: mov  w9, #0x904
2d1b4: movk w9, #0x40, lsl #16
2d1dc: stur w9, [x8, #0xff]      ; x8 = sp+0x39b, base = sp+0x494 -> +0x06
```

The receiver agrees: `duss_event_send_sync` (lib `0x195650`) zeroes `+0x04`
unless attrib bit `0x2000` is set, and `duss_event_send_sync_v2` prints
`to machine=0x%04x host=0x%04x` from `+0x04`/`+0x06` and reads attrib from
`+0x08`. So the selector is the **destination DUML host**, and the three call
sites pick three endpoints of the modem:

| Host | Sender / msg | Meaning |
|---|---|---|
| `0x0900` | `sa_relay_get_profile` `0x09/0xFB` | profile query |
| `0x0901` | `sa_heartbeat_task` `0x00/0x00` | "Ping Modem" (default, overridable) |
| `0x0904` | `sa_relay_shutdown_pigeon`, `sa_send_reboot_device_to_modem` `0x00/0x0B` | reboot / power-off |
| `0x0907` | `sa_relay_route_switch` `0x51/0x0F` | route switch |

Two corrections to the earlier mapping. First, `0x400907` is the **route
switch** destination, not the reset: the unplug path re-sends the same
`0x00/0x0B` to `0x0904` with len 2 and payload `{0,1}`. Second, that payload
byte is a mode, not a constant: `1` on the unplug/reset path, `2` on the
shutdown path, and `dji_sys` puts a reboot-reason byte first (`{reason,2,…}`,
len 14).

`0x09` is host type 9. `duss_parse_host_id` (lib vaddr `0xeb8e0`) is a 32-entry
`strcmp` over a name table (Ghidra `0x36d408`, `.data.rel.ro`, filled by
relocations at load); index 9 is `vt_air`, 14 `vt_gnd`, 25 `imu`, 28 `glass`.
The plaintext route keys in `dji.json` confirm the encoding —
`"90"`→`vt_air` 0, `"1c1"`→`glass` 1, `"192"`→`imu` 2, i.e.
`(type << 4) | index` — so `0x0904` reads as **`vt_air:4`**.

That is the modem/air-side host space, not a local process: there is no
`@/duss/mb/0x904` socket (live mailboxes: `0x0`, `0x1c00–0x1c07`, `0x1d02`,
`0x1f00`, `0x500`, `0xe03`, `0xe04`, `0xe07`, `0x1704`), and no route table in
`dji.json` has a `"94"` entry. The strongest identification is in `dji_sys`:
`sys_platform_e1e_wm260_reset` (vaddr `0xe19c0`) runs

```
e19f0: adrp x0, 0x39000
e19f4: add  x0, x0, #0x584        ; "echo 'REBOOT: Send power off cmd to
                                  ;  sdrs_agent for rebooting p1 with e1e'"
e19f8: bl   system@plt
e1a20: mov  w8, #0xb
e1a24: mov  w9, #0x904
e1a28: mov  w10, #0x2
e1a38: str  w8,  [sp, #0x84]      ; msg_id
e1a40: strh w9,  [sp, #0x8a]      ; dst_host = 0x0904
e1a3c: mov  w8, #0xe
e1a4c: str  w8,  [sp, #0x94]      ; len = 14
e1a34: strb w20, [sp, #0x98]      ; data[0] = *(u8*)(arg+0x14)
e1a44: strb w10, [sp, #0x99]      ; data[1] = 2
e1a48: stur x22, [sp, #0x9e]      ; data[2..9] = *(u64*)(arg+0x1a)
```

The kmsg string is at file `0x39584` (rodata, no segment delta). So `0x0904` is
the peer `dji_sys` itself calls the modem's `sdrs_agent` and "p1". ✅

**Open, falsifiable:** the exact index is not in any route table, so the field
router (`duss_mb_field_router_find_rt_locked` → `mb_field_route_table_query`)
must resolve `0x09xx` by *field* (the `route_control item_target/item_index`
model) rather than by exact host. If it does not, the `0x00/0x0B` to `0x0904` is
a silent no-op: `dji_sys` sends it with attrib 0 (async) and the agent's relay
copy is never reached. The test in 5.8 distinguishes the two.

### 5.7 Which transport the relay handle is

**The agent's own DUSS event client, not Pigeon's CDC channel.** `sa_event_start`
creates one client with `duss_mb_create_route_table(cfg, "sdrs_agent_service",
"sdrs_agent", …)` and `duss_event_create_client(…, &client)`, storing it at
`sa_info+0x20`; every `sa_relay_*` and `sa_heartbeat_*` sender passes
`*(sa_info+0x20)` as the client. Nothing else writes that slot. The client's own
host is `vt_gnd:4` = `0x0e04` (`wlm_cfg.json` `sdrs_agent_host_id`).

The *data* path is separate: `sa_relay_dev_init()` builds `libwlm` bulk channels
(`liveview`, `download`), and `sdrs_dev_ttyacm.c` parses `/dev/ttyACM%d` but is
not used here — there is no `ttyACM` device on the unit and no second CDC USB
device (only `2ca3:1020`, `2ca3:0040`, `18d1:d00d`). ✅

### 5.8 Exact `duss_shell` invocation, and the minimal test

`duss_shell` is not a frame injector: it sends `0x00/0x89` (the shell command,
argv joined by spaces) to the *connector's* host, and that host's
`duss_event_shell` (lib vaddr `0x1a2570`) dispatches `msg_send` to
`_shell_msg_send_task_entry` (lib vaddr `0x1a8040`). The task builds a plain
message: `msg_id = (cmd_set << 16) | cmd_id`, `dst_machine = target_machine`
(default 0), `dst_host = host_id`, `attrib = 0x40`, `len/data` from `data=`.

Config lives in `/data/dji/duss_shell.conf`; ids are parsed with `0x%x`, so a
bare `1` is read as the command, not a config id. The built-in default is target
`glass:1` = `0x1c01` (from `dji.json` `system_service/system`) with client
identity `test/diag` (`test:7` = `0x1e07`); a saved config overrides both, and
the `0x00/0x89` goes to the *target*, so the shell executes in that host's
context. Minimal form:

```
duss_shell msg_send host_id=0x904 cmd_set=0x0 cmd_id=0xb data=0002
```

`[s]`/`[r]` only mark where `data=` starts; they do not change the frame. For
the `dji_sys` form use 14 bytes, `data=<reason>02` plus 8; for the WLM power
frame use `host_id=0xe04 cmd_set=0x51 cmd_id=0x1d` with 54 bytes, agent-type
byte 3 = 0 (SDR) and the level at index 4. `duss_shell` flocks
`/tmp/dji_mb_ctrl_<mach>_<host>.flock`; that file is writable from
`dji_services:s0`, not from the adb `su` domain (see 5.9).

Test, cheapest first:

1. **Route, no RF.** Run the `0x0904` send with the agent's log level raised (or
   watch for `-1007` / "Can't find the target ctx"). If it routes, the field
   router resolves `vt_air` by field and the index is fine.
2. **RF.** With an analyser on `2460/2472 MHz`, send
   `host_id=0x904 cmd_set=0x0 cmd_id=0xb data=0002`. Carriers drop and
   `2ca3:1020` stays → `0x0904` is a real modem endpoint and the soft reboot is
   the clean lever. Nothing changes → send the WLM frame with level 2 to
   `0x0e04`; the pins drop and `2ca3:1020` disappears (needs a bring-up).

### 5.9 Delivery test on N3 (2026-12-12): the `0x0904` route is absent

The minimal test from 5.8 was run from `u:r:dji_services:s0`. The adb `su` domain
cannot even initialise `duss_shell` (it fails to create
`/tmp/dji_mb_ctrl_0x9001e07.flock`, `Permission denied`), so the "writable as
`su:s0`" note above is wrong for this build.

```
duss_shell msg_send host_id=0x904 cmd_set=0x0 cmd_id=0xb data=0002
msg_send to 0x904 use msg_id 0xb, length 1, data 02
failed count: 1/1 v3_flag:0
[0]msg send error:-1007 Fail for no enough resource
```

`dji_sdrs_agent` and `dji_gfsk_agent` PIDs did not change and nothing rebooted.
The reason is in the tables: **no service's `mb_route_table` has an entry for
`vt_air:4`.** `glass_service/gls_sdr` has `90`, `91`, `95`, `97`; `system_service`
the same; `camera_service` has `92` and `96`; nothing has `94` (or `904`). The
`0x00/0x0B` frame therefore cannot be delivered through any compiled route on
N3 0900, and `-1007` is the router saying so, not a transient queue error.

Consequence: the DUSS path is not the lever on this build unless the route is
registered at run time when P1 is up (untested here — there is no 2.4 GHz
receiver). The WLM `0x51/0x1D` frame to `0x0e04` remains the candidate, and it
still needs the RF test.

Not established: whether the 2.4 GHz carriers are the SDR/modem at all. The
GFSK agent (`0x0e03`) drives a separate "gfsk modem" (`gfsk_ci_test_reset_modem`
exists) and its power level 0 calls `gfsk_gpio_pwr_ctrl(…, 0)` (RF off), while
the blackbox logs show level 0 being reported continuously. Correlating the
carrier with either module still needs the receiver test from 5.3.

## Radio service observations

### `dji_sdrs_agent` Surface — Boot Control, Relay, GPIO Map & "Pigeon"

**Status: ⚠️ static analysis of the live G3 `fw 1400` binary (`/system/bin/dji_sdrs_agent`,
419,240 B, aarch64, stripped, Android 28) + `/system/etc/dji.json`; GPIO levels not yet
exercised.** What the stock agent controls, and the open pins for the TX and module
work. Pulled read-only 2026-12-10; binary kept out of the repo (vendor artifact).

---

#### 1. The power/reset GPIO map (from `dji.json`, `sdrs_agent_service/configuration`)

| Pin | Group/Port/Index | Role (string evidence in `sa_bootctrl.c`) |
|---|---|---|
| `reset_pin` | G0/P0/I0 | Sparrow2 die reset — "hold P1/S1 reset pin" / "release P1/S1 reset pin"; pulsing this is our existing BootROM dance |
| `sys_power_pin` | G3/P0/I0 (`power_level: high`) | modem/system power rail — "request power off/reset/on modem" |
| `fem_power_pin` | G3/P0/I3 (`power_level: high`) | **FEM/front-end power** — `sa_rf_power_pin_ctrl`, "rf_power_ctrl pin set low/high" |
| USB hub reset | (pin in code, not in json excerpt) | "hold/release usb hub reset pin" — the SoC talks to the radios **through a reset-controlled USB hub** |

`sa_reset_pin_init` loads this configuration ("Load reset-pin configuration failed!").
`power_need_init: 0`. This is the concrete map POC 2.2 asked for; bench confirmation
(pull the FEM pin low/high and measure) is the remaining half.

#### 2. Boot control (`bootctrl`)

`configuration/bootctrl/usb`: `{dev_path: /sys/bus/usb/devices, bus: 1, btrom_pid: "0040",
btloader_pid: "d00d"}` — the agent itself performs the full volatile bring-up dance
(strings: `brload %s fail`, `brload bootarea image success`, `fastboot %s fail/success`,
`start flashing device, stop device monitor`, `reopen device monitor`). It watches USB
uevents (`sa_uevent` + `duss_event_regist_uevent_cb`; parsed fields include `firmware`,
`partition_name`, `mod_alias`, `accessory`, `dev_state`) and completes with the marker
file **`/dev/.pigeon_bringup_done`**. Not present on a healthy booted unit — it is a
transient bring-up marker.

#### 3. The "Pigeon" surface (second module behind the relay)

`sa_relay` (source dir `sa_relay/src/sa_relay_core.c` in DJI's tree):

- **P1 = Pigeon 1, S1 = Sparrow 1** — the reset string "hold P1/S1 reset pin" names two
  modules. The Goggles 3 radio board carries at least two radio modules behind one USB
  hub, and the agent can power/shutdown/reset them independently
  (`sa_relay_shutdown_pigeon`, `sa_relay_reset_pigeon`, "request power off/reset/on
  modem", "request hold/release modem").
- **Pigeon attaches over USB CDC**: the agent scans `/sys/class/tty/ttyACM%d`, reads
  `device/modalias`, parses `vid/pid/m_int_id` (`%*[^:]:v%4xp%4xd`), and opens
  `/dev/ttyACM%d` (`sdrs_ttyacm_channel_parse/active`, `find_ttyacm_name`).
- `sa_relay` functions: `get_profile`, `set_profile`, `route_switch to %d`,
  `try_open` (active stream channel / change relay only), plus `sa_relay_libwlm_init`
  — the relay ties into WLM (Wi-Fi Link Manager, DUML `0xee`). Profile + route switching
  suggests Pigeon is a second transport (Wi-Fi/companion-link class) the agent can
  switch the stream onto.
- Heartbeat: `device_heartbeat_ack/handle`, property `dji.p1.heartbeat_disable`,
  `heartbeat/N_reset_max: 100`.
- **Live check on our G3:** no `ttyACM*`, no `/dev/.pigeon_bringup_done` — Pigeon is
  powered down / not populated in the current mode (or absent on this board revision;
  the agent binary ships the surface regardless).

**Consequence for the 1403/2.4 GHz question** (`radio-control-and-telemetry.md` §5 left
"exact SPI master unverified"): the agent's own control path for the second module is
**USB CDC-ACM, not SPI** — the ttyACM channel code is the 2.4 GHz control link's host
side on this generation, and the ELRS report's "CDC-ACM check" experiment is answered
for the agent's own traffic: the kernel carries the CDC class driver and the agent
already consumes it.

#### 4. Route tables

The agent maintains internal route tables (`Route table %d: dev name %s, status = %d`,
Enable/Disable per entry, `/dev/%s`) — the mapping of its 11 USB interfaces into
channels (`/bulk/s2`, `s2_da`, `s2_remotefile`, `usb0bulk10`, ...). Useful for
understanding which interfaces are safe to co-claim and what the agent re-opens when
`dji.sdrs_agent_service` returns to 1.

#### 5. Open items

1. Exercise the FEM power pin (G3/P0/I3) on the bench and measure the RX/TX front-end
   effect (POC 2.2's live half; pairs with the TXDFE carrier POC 2.1).
2. Determine Pigeon's vid/pid (the modalias parser is in the binary; a USB bus sniff
   during a mode that powers it — or a relay `try_open` — would reveal it).
3. Check whether any G3 board revision / region variant actually populates Pigeon
   (the `.pigeon_bringup_done` marker's absence on ours is consistent with both).
4. The `sa_relay` route-switch table: enumerate profiles (get_profile reply layout)
   to see which transports the agent believes exist.

#### 6. Related

- [tx-path.md](tx-path.md) §2 — the FEM/PA row now has its pin.
- [poc-backlog.md](poc-backlog.md) §2.1–2.4 — the TX experiment queue this feeds.
- [sparrow2-architecture.md](sparrow2-architecture.md) §1 — the die-side USB map
  (this doc is the host-side agent view of the same hardware).
