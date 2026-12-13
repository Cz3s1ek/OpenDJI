# Pigeon SDR Command Map — `SDR_AP_CMD_*`, hdvt frames, DUSS routes & exec surfaces

**Status: ⚠️ static / inferred from the decrypted Pigeon firmware and the host
E3T binaries; the LK bringup and `getvar` are ✅ live (2026-12-12).** This is the
structured companion to [`pigeon-zv900-architecture.md`](pigeon-zv900-architecture.md).
It answers "what do I send to the Pigeon, and from which domain?".

Method: `dji_hdvt_gnd` and `dji_sys` are stripped ARM EABI5 **Thumb-2**; functions
were recovered from `.ARM.exidx` and disassembled with capstone. PC-relative
string references were resolved from `ldr rX,[pc,#imm]` + `add rX,pc`; call sites
from BL/BLX immediates. `cp_RTOS` is ARM32. Artifacts: the decrypted
`normal_*`/`cp_*` chunks and the extracted Pigeon rootfs (see the architecture
doc for the container map).

> Confidence: `[static]` = read from disassembly/strings/JSON/scripts;
> `[inferred]` = derived from static evidence; `[live]` = verified on the bench.
> `SDR_AP_CMD_*` are **hdvt AP→CP opcodes**, not DUSS message IDs.

---

## 0. TL;DR

| Question | Answer |
|---|---|
| What are `SDR_AP_CMD_*`? | Opcodes in the **hdvt AP→CP** frame (`0xFEEDFACE`), written to a `/dev/dmi_msg_*` char device. They are **not** DUSS `msg_id`s. |
| How do I read a Pigeon core register? | `SDR_AP_CMD_SDR_DEBUG_READ` = **set 3, id 0x06**; payload `u32 address; u8 processor_source; u8 data_type` (6 B). |
| How do I write one? | `SDR_AP_CMD_SDR_DEBUG_WRITE` = **set 3, id 0x07**; payload `u32 address; u32 value; u8 processor_source; u8 data_type` (10 B). |
| How do I reach the Pigeon service? | DUSS `vt_gnd` index 0 (`0x0e00`) = `dji_hdvt_gnd`; index 1 (`0x0e01`) = `dji_sys`; index 2 (`0x0e02`) = `dji_amt`. |
| What is the root-exec surface on the Pigeon? | `dji_amt` runs a framework-supplied command string with `popen(cmdstr)`; endpoint `amt_service.AMT` = `vt_gnd/2` `[static/inferred]`. |
| What is the live bootloader path? | `gpio0` reset → BootROM `2ca3:0040` → `die_probe brload bootarea.img` → LK `18d1:d00d` (`eagle-fpga`, `version:0.5`) ✅ live. |
| What is the blocker for DUSS? | `su:s0` cannot use the running service's route table/shm; `dji_mb_ctrl`/`duss_shell` return `-1007`. The fix is a service-domain exec, not more config. |

---

## 1. hdvt AP↔CP frame (`hdvt_send_cmd_to_cp` @ `0x226d4`)

Signature `hdvt_send_cmd_to_cp(int fd, u8 cmd_set, u8 cmd_id, const void *payload,
u16 len, …)`; emitted with `write(fd, frame, 7+len)` at `0x2277a` (PLT `0x3f50`
= `write`, not `duss_event_send`). `fd` comes from the context at `+0xc4`
(a `/dev/dmi_msg_*` character device).

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | magic `CE FA ED FE` = **`0xFEEDFACE`** |
| 4 | 2 | u16 LE: bits[0:9] = **`data_size = 1 + payload_len`**; bits[14:15] = **`cmd_set` (2 bits)** |
| 6 | 1 | **`cmd_id`** |
| 7 | N | payload |

The CP asserts on the same magic and `data_size < MAX_AP_CP_CMD_SIZE`
(`cp_RTOS` `0x5882c`). CP→AP additionally uses bits[2:3] of byte 5
(`cp_RTOS` `0x5874c`). `cmd_set` is a 2-bit class/domain (observed 1, 2, 3;
likely target-processor) `[inferred]`.

---

## 2. `SDR_AP_CMD_*` name → set/id

| Name | Set | Id | Send site | Sender |
|---|---:|---:|---|---|
| `SDR_AP_CMD_SDR_DEBUG_READ` | 3 | `0x06` | `0x24964` | `hdvt_sdr_debug_read` @ `0x248e4` |
| `SDR_AP_CMD_SDR_DEBUG_WRITE` | 3 | `0x07` | `0x24ac6`, `0x254da` | `hdvt_sdr_debug_write` @ `0x24a38` |
| `SDR_AP_CMD_SET_VT_CONFIG_INFO` | 3 | `0x09` | `0x89dc`, `0x8b4a`, `0x8cec` | `hg_hdvt_set_racing_sdr_info` @ `0x8934` |
| `SDR_AP_CMD_REQ_SDR_RT_STATUS` | 3 | `0x0d` | `0x24868` | @ `0x24808` |
| `SDR_AP_CMD_REQ_FREQ_ENERGY` | 3 | `0x0e` | `0x24796` | @ `0x24770` |
| `SDR_AP_CMD_REQ_SDR_LOG` | 3 | `0x10` | `0xbbe6` | @ `0xbb34` |
| `SDR_AP_CMD_SET_RF_CERT_CONFIG` | 3 | `0x12` | `0x2466e` | @ `0x2463c` |
| `SDR_AP_CMD_PUSH_FC_OSD` | 3 | `0x13` | `0xec46`, `0x12f2c` | @ `0xebb4` / @ `0x12de0` |
| `SDR_AP_CMD_SET_GPS_PUSH_CONFIG_ACK` | 3 | `0x14` | `0x11094` | @ `0x10f54` |
| `SDR_AP_CMD_PUSH_GPS_INFO` | 3 | `0x15` | `0x10fba` | @ `0x10f54` |
| `SDR_AP_CMD_SET_SDR_SILENT` | 1 | `0x19` | `0x1183c` | @ `0x11810` |
| `SDR_AP_CMD_CHANNEL_TEST_REQ` | 1 | `0x1e` | `0xf89e` (set1), `0x107dc` (set2 iperf) | `hg_hdvt_autotest` |
| `SDR_AP_CMD_SDR_FACTORY_REQ` | 1 | `0x1f` | `0x6bde` | `hg_hdvt_sdr_factory_mode_req` |
| `SDR_AP_CMD_SET_ANALOG_MODE` | 1 | `0x2e` | `0x10d32` | @ `0x10d08` |
| `SDR_AP_CMD_RM_COUNTRY_CODE_SET_REQ` | 1 | `0x33` | `0x6d86` | @ `0x6d18` |
| `SDR_AP_CMD_RM_COUNTRY_CODE_GET_REQ` | 1 | `0x34` | `0x8290` | @ `0x8224` |
| `SDR_AP_CMD_MAC_PARAM_GET_REQ` | 1 | `0x39` | `0xfe4e` | `hg_hdvt_autotest` |
| `SDR_AP_CMD_PHY_PARAM_GET_REQ` | 1 | `0x3b` | `0xff1e` | `hg_hdvt_autotest` |
| `SDR_AP_CMD_SEARCH_REQ` | 1 | `0x3f` | `0x6ee0` | @ `0x6e5c` |
| `SDR_AP_CMD_SELECT_UAV_REQ` | 3 | `0x40` | `0x6fda` | @ `0x6f70` |
| `SDR_AP_CMD_WATCH_MODE_QUERY` | 3 | `0x45` | `0x85f6` | @ `0x8584` |
| `SDR_AP_CMD_SIGNAL_STRENGTH_CONFIG` | 3 | `0x46` | `0x7eba` | @ `0x7e30` |
| `SDR_AP_CMD_DFS_CAC_REP_IND` | 3 | `0x53` | `0x10dc2` | @ `0x10d98` |
| `SDR_AP_CMD_MU_FPV_CONFIG_REQ` | 3 | `0x5b` | `0x11488` | `hg_hdvt_mu_fpv_config_req` |
| `SDR_AP_CMD_PEER_CANCEL` | 3 | `0x64` | `0xce94` | @ `0xc84c` |
| `SDR_AP_CMD_RELAY_FREQ_PEER_START` | 3 | `0x65` | `0x11398` | `hg_hdvt_relay_freq_peer_req` @ `0x1136c` |
| `SDR_AP_CMD_RELAY_FUNC_SWITCH` | 3 | `0x69` | `0x112a8` | `hg_hdvt_relay_func_sw_req` @ `0x1127c` |

Extra AP→CP ids without an `SDR_AP_CMD_*` log string: `0x1c/3` scan-freq
(`0x69ec`), `0x30/3` racing-phy-check (`0x6a7c`), `0x3a/1` autotest param-set
(`0xffbc`), `0x4b/3`, `0x57/3`.

> **Copy-paste caveat:** DJI reuses the string `"SDR_AP_CMD_SET_VT_CONFIG_INFO
> failed"` in unrelated branches (e.g. `hg_hdvt_racing_phy_check_req`). The
> table uses the actual send-site immediate, cross-checked against each
> function's own info log. `[static]`

CP→AP names with log strings: `SDR_CP_CMD_FREQ_PEER_DEVICE_INFO`,
`SDR_CP_CMD_PUSH_VT_SIGNAL_QUALITY`, `SDR_CP_CMD_TIME_SYNC_IND` (ids live on the
CP, not recovered).

---

## 3. `hdvt_sdr_debug_read/write` payloads

`hdvt_sdr_debug_read` **`0x248e4`** (cmd 6 / set 3); `hdvt_sdr_debug_write`
**`0x24a38`** (cmd 7 / set 3). Log formats confirm the field names
(`0x4806e` / `0x4811a`).

**Incoming DUSS payload** (read before in-place repack):

| Offset | Size | Field |
|---|---:|---|
| `+0x10` | u16 | msg length (reused as send len) |
| `+0x14` | u8 | **`processor_source`** |
| `+0x15` | u8 | **`data_type`** |
| `+0x16` | u32 | **`address`** |
| `+0x1a` | u32 | **`value`** (write only) |

**Outgoing CP payload** (repacked at `buf+0x14`):

| Command | Layout |
|---|---|
| READ (6 B) | `u32 address; u8 processor_source; u8 data_type` |
| WRITE (10 B) | `u32 address; u32 value; u8 processor_source; u8 data_type` |

Naturally aligned CP struct; the length is preserved because both orders are the
same size `[inferred]`.

---

## 4. `dji_sys` — `sys_run_cmd`, PM, DUSS registrations

| Item | Value |
|---|---|
| `sys_run_cmd` | **`0x157a0`** |
| Exec | `system(cmd)` at **`0x157b6`** (PLT `0x8b04`) |
| Return | `WEXITSTATUS` via `ubfx`; log `"SYSTEM: run shell script fail…"` (`0x743e9`) |

It **does** run arbitrary shell strings, but all 32 callers pass fixed/format
strings (`busybox ifconfig %s %s`, `iptables …`, `ip addr add %s dev %s`,
`sysmode run %s`, `echo %s > %s/gpio%d/direction`, …). Also
`popen_run_cmd_and_log` (`0x8fc20`). **Verdict: not a remote arbitrary-exec
primitive by itself.**

DUSS dynamic registrations (`duss_event_register_dynamic_command` PLT `0x935c`,
6 sites):

| Site | Set | Id | Handler | Purpose |
|---|---:|---:|---|---|
| `0x46c3a` | 0 | `0xa3` | `sys_wm260_usb_state_handle` @ `0x46ca4` | WM260 USB hub |
| `0x4ae20` | 6 | `0x3a` | `sys_ac103_usb_otg` @ `0x49a0c` | AC103 charger OTG |
| `0x4af20` | 4 | `0x69` | `sys_event_input_report` @ `0x4ba28` | key/touch |
| `0x4d20a` | 6 | `0x3a` | `sys_wm162_usb_otg` @ `0x4d4d8` | WM162 OTG (alt board) |
| `0x6971c` | table | table | `duss_register_cmd` | param-manager set |
| `0x2b91c` | table | table | registry walker | multi-group |

Param-manager API names at `0x96600`: `api_usr_get/set/def_param`,
**`api_usr_ask_table`**, `api_usr_ask_param`, `*_cfg_item_*_by_hash`.
> **`api_ask_table_or_excute_cmd` does not exist** as a literal anywhere in the
> artifacts; the closest real surface is `api_usr_ask_table`/`api_usr_set_param`.
> `[static]`

---

## 5. DUSS route tables (key entries)

Host `glass_service.mb_route_table.gls_sdr` (local `glass/0`) includes
`e0..e7 → vt_gnd` with `local: glass/1`, `1c0..1c7 → glass`, `1d0/1d2 →
blackbox`, `1e0/1e6/1e7 → test`, and `1b0 → wifi_gnd`. The `sdrs_agent` table
(local `vt_gnd/4`) has `e0/e1/e2/e4/e7 → vt_gnd` enabled with `local: glass/1`;
this is the table the running agent owns.

Pigeon `vtgnd_service.mb_route_table.vt_sdr_fc` (local `vt_gnd/0`) has the
important local entries:

| Key | Status | Target | Index | Channel |
|---|---|---:|---|
| `e0` | 1 | `vt_gnd` | 1 | local |
| `e2` | 1 | `vt_gnd` | 2 | local |
| `e4` | 1 | `vt_gnd` | 4 | bulk |
| `e6` | 1 | `vt_gnd` | 6 | bulk |
| `e7` | 1 | `vt_gnd` | 7 | bulk |
| `1c0..1c7` | 1 | `glass` | 0..7 | bulk |
| `1d2` | 1 | `blackbox` | 2 | bulk |
| `1e0` | 1 | `test` | 0 | local |
| `192` | 1 | `imu` | 2 | uart |

Pigeon `system_service.mb_route_table.system` (local `vt_gnd/1`) maps most
targets to `local: vt_gnd/0`; this is the `dji_sys` service side. Pigeon
`amt_service.mb_route_table.AMT` (local `vt_gnd/2`) maps `e0 → vt_gnd/0`,
`e2 → vt_gnd/2`, `d4/d5 → ve_gnd`, etc.

Service identity: Pigeon `AMT=vt_gnd/2`, `vtgnd_service=vt_gnd/0`,
`system_service=vt_gnd/1`; host `glass_service=glass/0`, `sdrs_agent=vt_gnd/4`.

---

## 6. Pigeon service / root-exec / file-write surfaces

### 6.1 Init services run as root

All `init.rc` services run as **root** (`u:r:dji_service:s0`; `dji_sec` =
`dji_sec`): `dji_sys`, `dji_hdvt_gnd`, `dji_amt`, `dji_sec`, `dji_monitor`,
`dji_wlm_slave`, `sdrs_log`, `setup_usb*`, `dji_console`, `console_hb`.

### 6.2 Console and ADB

| Surface | File | Behaviour |
|---|---|---|
| Root serial console | `init.rc` `service console /system/bin/sh` | `console`, `user root`, not disabled |
| UART mux | `dji_setup_uart.sh` | writes `0xf0a410c8`/`0xf0a410cc` (prod vs non-prod) |
| **ADB** | `setup_usb.sh` | if **not**(`mp_state=production` **and** `secure_debug=0`) → `setprop sys.usb.config …adb` |
| ADB gadget | `init.pigeon.usb.configfs.rc` | `service.adb.tcp.port 5555`, `start adbd`, `ffs.adb` → f6, UDC `f0100000.usb` |
| Build | `default.prop` | `ro.debuggable=1`, `ro.secure=1`, userdebug, test-keys |

ADB (USB + TCP 5555) is available whenever not production, or production with
`secure_debug != 0`.

### 6.3 `dji_amt` — factory/AMT executor (highest-value Pigeon exec)

> **Live access note:** the host `amt_service` / `AMT` table (local `glass/2`)
> has `e2: vt_gnd idx=2 local=glass/1`, but `duss_shell config 0 0x900 0xe2
> amt_service AMT` returns `Create route item 0xe:0x2's channel result=-1001`,
> `Bind socket fail! errno=98` (`EADDRINUSE`), and the vector lookup for
> `0900:00e2` fails. The running `dji_amt` owns the socket; reaching this
> endpoint needs a service-domain exec (or a Pigeon-side primitive).

**AMT `task_start` payload** (DUSS event payload starts at `+0x14`):

| Offset | Size | Field | Validation |
|---|---:|---|---|
| `+0x00` | u32 | `msg_id` (runtime) | logged `"AMT Get msgid[%u] cmd (len %u)from fwk."` |
| `+0x10` | u32 | payload length | must be > `0x20d` (≥ `0x20e`) |
| `+0x14` | u8[0x200] | `params[]` (script arguments) | copied to task context |
| `+0x214` | u32 | `param_len` | ≤ `0x200` |
| `+0x218` | u32 | `cmd` (AMT command selector) | — |
| `+0x21c` | u32 | `timeout` (ms) | must be non-zero |
| `+0x220` | u16 | `cmdstr_len` | ≤ `0x200` |
| `+0x222` | char[] | **`cmdstr`** (arbitrary shell string) | copied and run |

`amt_alloc_and_run_task_thread` → `popen(cmdstr)` at host `0x37a0` / Pigeon
`0x2d76`; no cmdstr whitelist. Preconditions: **ENG/factory state**
(`pro_state` `0xf0`/`0xf1`) or `androidboot.secure_debug=1`, a **one-time auth
blob** (`check_onetime_auth_msg`, fail → `0xe6`), non-zero timeout and in-bounds
lengths; file transfers additionally need CRC32. The host `dji_amt` does **not**
forward an arbitrary `cmdstr` to the Pigeon — its only `duss_event_send_sync`
sites are auth/unrd/onetime responses and the factory notify
(`msg_id 0x00061a80`, dst `vt_gnd/2`, `+0x00 u32 0x44`, `+0x06 u16 subnode`,
`+0x08 u16 0x40`, `+0x0c u16 seq`, `+0x10 u32 size`, `+0x14 data`). The Pigeon
AMT service is addressed independently at `vt_gnd/2`. `[static/inferred]`

Imports `popen`, `pclose`, `system`, `fopen/fwrite`, `chmod`, `mkdir`,
`amt_get_nonce`, `unrd_*`. Strings: `"AMT Get msgid[%u] cmd (len %u)from fwk."`,
`"amt start req"`, `"cmdstr %s"`, `"AMT cmd output: %s"`, CRC32/file/chmod
messages, built-in scripts (`get_upload_*`, `burn_otp_*`, `pro_sparrow_0.sh`,
`set_test_result.sh`). Flow: receives an AMT command **and a command string from
the framework**, runs it with `popen(cmdstr, …)` at **`0x2d76`**, streams output,
receives CRC32-checked files + `chmod`. → **root-level arbitrary command exec +
file write** over DUSS (endpoint `amt_service.AMT` = `vt_gnd/2`)
`[static/inferred]`.

### 6.4 Other exec/file-write

| Binary | Mechanism | Notes |
|---|---|---|
| `dji_sys` | `system()` (`0x157a0`), `popen` (`0x8fc20`) | fixed/format commands |
| `dji_hdvt_gnd` | `popen_run_cmd` @ `0x24c6c` | only `cat /proc/cmdline`, board-id |
| `dji_hdvt_gnd` | `/dev/mem` mmap, `hdvt_sdrs_ctrl_section_write`, `sync_state create file`, `/dev/block/mmcblk0p10..13` | shared-section / raw-flash writes |
| `duss_shell` | DUSS CLI (`ping`, `execute`, `msg_send`, `capture`, `dump`, `diag`, `route_control`) | no `system()` import |
| `sdrs_log_cmd hdvt N` | CP control channel | 18 pair, 19 reverse, 22 reboot |
| `dji_state_pro.sh` / `pigeon_state_pro.sh` | GPIO/regulator + `amt_test_cmd efuse` | production switch |
| `dji_blackbox` | `log_expo_generate_todo_list` → `sh -c "busybox tar -cf - %s \| pv \| pigz"` from `/blackbox/info/*.json` paths | real sink, but **AP `dji.json` has no `log_export`** (0 hits), so `0x00/0xEB` returns `0xFF`; the **Pigeon `dji.json` has 9 `log_export` entries**, so it is latent on the die. Trigger `0x00/0xEA` `01` + `0x00/0xEB` mode 1; `stat()` must pass, inject in a directory name. |

### 6.5 Network

`rndis0=192.168.100.2`; `dmi_data_ip` carries `192.168.41/100/101.0/24`;
`192.168.50.0/24` via `rndis0`; `ip_forward=1`, `proxy_arp=1`, 4 MiB socket
buffers.

---

## 7. Shared status block (`modem_info.sh`)

Bases: **`0xFFFC1000`** (`topinfo_base`) and **`0xFFFC1100`**
(`topinfo_legacy_base`). Read via `busybox devmem`.

| Symbol | Address | Width | Meaning |
|---|---:|---:|---|
| `boot_status_apa7/rta7/m0/x1643` | `FFFC1000/04/08/0C` | 32 | core boot status words |
| `boot_status_4500_0/1` | `FFFC1010/14` | 32 | X4500 core boot status |
| `dsp_build_date/time` | `FFFC1070/7C` | 12 A | DSP build strings |
| `cpa7_build_date/time` | `FFFC1088/94` | 12 A | CP ARMA7 build strings |
| **`dbg_cp_ready`** | `FFFC1117` | 8 | **`0x55` = CP ready** |
| **`cp_state`** | `FFFC111C` | 8 | 0 not-work, 1 pairing, 2 normal, 3 lost, 4 arma7-err, 5 dsp-err, 6 amt, 7 search, 8 random-access |
| `cp_report` | `FFFC111D` | 8 | 0 idle, 1 pairing, 2 connected |
| `cp_report_seq` | `FFFC111E` | 8 | seq counter |
| `cp_boot_status0/1` | `FFFC1120/24` | 32 | must be `0xBBEE3388` / `0x00003344` |
| `uav_or_gnd` | `FFFC1130` | 8 | 0 illegal, 1 UAV, 2 GND, 3 GLASS |
| `ap_reboot_flag` / `force_assert` | `FFFC1140/43` | 8 | reboot req / force CP assert |
| `cpa7_version_*` | `FFFC1188..8B` | 8 | CP version bytes |
| `dsp_version_*` | `FFFC1190..93` | 8 | DSP version bytes |

Other regions: `nvram_uncal_base=0x0B52A000` (gnd_id `+4`, uav_id `+0xC`,
run_time `+0x18`), `dsp_assert_info=0x118FF000`, `mcore_sys_tick=0xFFFB3070`,
`mcore_canspi_rxb/txb=0xFFFB307C/80`, `mcore_built_*=0xFFFB3084..8B`.

`modem_info.sh` map: `pair` → write `cp_state=0x80`; `state/cps` → decode
`cp_state`; `boot` → check boot words + ready; `ver/VER` → version words;
`pairid` → uav/gnd id; `reboot [0|1|2]` → `sdrs_log_cmd hdvt 22`; `reverse` →
`hdvt 19`; `auto` → `hdvt 18 [master|slave|sub]` + poll `cp_report`.

---

## 8. Live LK path (verified 2026-12-12)

The Pigeon bootloader is reachable without any service-domain exec:

```sh
# 1. Stop the host agent, pulse gpio0
setprop dji.sdrs_agent_service 0
echo 0 > /sys/class/gpio/export; echo out > /sys/class/gpio/gpio0/direction
echo 0 > /sys/class/gpio/gpio0/value; sleep 1
echo 1 > /sys/class/gpio/gpio0/value
# 2. BootROM 2ca3:0040 appears on 1-1; raw usbfs brload
DIE_PROBE_ALLOW_SEND=1 /data/local/tmp/die_probe \
  /dev/bus/usb/001/00N brload /vendor/modem_firmware/pigeon/bootarea.img
# 3. LK 18d1:d00d appears on 1-1
DIE_PROBE_ALLOW_SEND=1 /data/local/tmp/die_probe /dev/bus/usb/001/00N fbgetvar
# fb< INFOversion:0.5
# fb< INFOserialno:0x123456
# fb< INFOkernel:lk
# fb< INFOproduct:eagle-fpga
# 4. Restore: with the agent running, pulse gpio0 again; the agent re-runs
#    brload + fastboot and the die returns to 2ca3:5002 in ~10 s.
```

`oem help` / `oem device-info` / `stage` / `get_staged` are
`FAILunknown command`; the Pigeon LK's fastboot set is minimal (`getvar`,
`download`, `flash`, `erase:`, `boot` stub, `continue`, `reboot`,
`reboot-bootloader`). There is **no** `stage`/`get_staged` RAM-dump path. The
UART console did **not** answer on host `ttyS1`/`ttyS0`/`ttyS2`/`ttyS4`; the LK
log console is the OP-TEE ramconsole, not a UART. `fbdownload`/`fbflash` are the
only image paths; a modified image is option 3 (not run).

`bootarea.img` is fully readable offline: 0x400 head + `IM*H` v2 PRAK/TBIE,
`TBIE-2020-02` + `PRAK-2020-01`, no efuse/inner layer. Chunks: `BLLK`
(`0x600`, `0x259dc`, `0xFAB80000`), `BLFA` (`0x25fe0`, `0x80`, `0xFABAE000`),
`PL*I` (`0x2c000`), `boardinfo`/`BDIF` (`0x2d000`/`0x2d0c0`). Partition gate:
`boot_verify_init` (`0xFAB87C38`) mode 0 = checksum-only when `se_lcs_get`
fails; `flash:modem-pub_key` initialises the verifier and loads the 0x400-byte
pubkey.

---

## 9. How to use this to own the SDR die

1. **Live LK (done):** enter BootROM/LK, `fbgetvar` to confirm; `fbflash` can
   stage images. Recovery is the agent's gpio0 re-run.
2. **Read-only SDR debug (next):** from a service-domain exec, send
   `SDR_AP_CMD_REQ_SDR_RT_STATUS` (set 3 / id `0x0d`) or
   `SDR_AP_CMD_SDR_DEBUG_READ` (set 3 / id `0x06`) to `vt_gnd 0x0e00/0x0e01`;
   validate against `modem_info.sh` (`0xFFFC1000`).
3. **Pigeon root exec (next):** reach `dji_amt` at `vt_gnd/2` and use its
   `cmdstr`/`popen` path; then `setprop sys.usb.config ... ,adb` and
   `adb connect 192.168.100.2:5555`.
4. **Do not** flash `modem-pub_key` or OTP/efuse; do not write TX/PA registers.

---

## 10. References

- [`pigeon-zv900-architecture.md`](pigeon-zv900-architecture.md) — hardware,
  boot chain, USB map, DTB/ICC map, rootfs, live attempts.
- [`sparrow2-architecture.md`](sparrow2-architecture.md) — the sibling die's LK
  methodology (same `2ca3:0040` → `18d1:d00d` IDs).
- [`../protocol/duml-and-duss.md`](../protocol/duml-and-duss.md) — DUSS
  `msg_send`/`duss_event_shell` grammar.
- [`../root-and-security/crypto-and-containers.md`](../root-and-security/crypto-and-containers.md)
  — `IM*H`/`TBIE` container background.
- `o-gs/dji-firmware-tools` — `IM*H` v2 parser and public `TBIE-2020-02` key.
- `ggurov/dji-goggles3-display-unit` — sibling Sparrow2 load chain, G2 Pigeon
  `cp.img` layout, fail-open partition gate.
