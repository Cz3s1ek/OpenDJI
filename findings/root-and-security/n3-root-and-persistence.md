# Goggles N3 Root Entry (`dji_blackbox` RCE) & Boot Persistence

**Confirmed live (N3 `e3t_zv300`, fw `01.00.0900`, build `29024`):**
1. **Session root (`dji_blackbox` RCE):** `dji_blackbox` runs as `uid=0` in `u:r:dji_services:s0`, which is allowed by SELinux to execute `/system/bin/sh`. Sending DUML frame `0x0a -> 0x5d`, `set 0x19`, `id 0x31`, `type 0x40` with payload `01 02 00 <len> <client string> 00` reaches `bb_event_cb_log_export_ext` (`0x5ff80`) → `bb_exp_ext_log_export_start` (`0x604f0`), which executes `"busybox df | grep <string>"` via unquoted `system()`.
2. **ADB root activation:** Running `/data/dji/boot-adb.sh` from that shell frees port 5037 (`/system/bin/adb kill-server`), sets `service.adb.root=1`, and toggles `sys.usb.config` to `rndis,mass_storage,bulk,acm,adb`, spawning `adbd --root_seclabel=u:r:su:s0`.
3. **Why `sys_perf` persistence fails cold reboots (live finding):** Although `sys_perf_monitor` executes unquoted filenames matching `ktop.log.*` inside `/blackbox/system/sys_perf/{0..3}`, it rotates the active directory `mod 4` on every boot and clears the new active directory before scanning. Therefore, cold reboots require a host-side trigger (`tools/root/n3_auto_root.sh`), while `sys_perf` hooks survive session/daemon cycles.
4. **Fw `01.00.1000` sanitization:** `dji_blackbox` added `bb_misc_path_char_whitelist_check` (`0x381f0`, 360 B), blocking shell metacharacters across all three export paths. `sys_perf_monitor` remained identical between `0900` and `1000`, and `/data` + `/blackbox` survive OTA updates.
5. **Fw `01.00.1100` (reported on issue #1, not mapped here):** the `0x19/0x31` handler still answers (`e8` = "ran, grep found nothing", not "no handler"; `e0` would mean no handler), so the injection point survives, but the paths around it differ: `/data/dji/boot-adb.sh` is absent on the reporting unit and the id map is not the `0900` one (`0xbc` and `0x3c` both answer `zv300 gl Ver.02`, `0x1c` answers `WM150 GL`). Treat `1100` as a separate profile until a unit is mapped; the practical route reported so far is a downgrade to `0900`.

---

## 1. Wire Protocol & Tools

- **Client:** [`tools/duml/exp_blackbox_rce.py`](../../tools/duml/exp_blackbox_rce.py) (dry-run by default; requires `--send --yes`).
- **Reply codes from `0x5d` (`19/31`):**
  - `0xe8`: handler alive, `df | grep` returned non-zero (shell ran).
  - `0x00`: `system()` returned `0` (injected command succeeded).
  - `0xd7`: exporter busy (`DAT_0018ca58 != 0`; clear with `--cancel` or `--stop`).
  - `0xe0`: handler missing or moved on this firmware build.
- **Arming `sys_perf` hooks:** [`tools/duml/perma_root_fast.py`](../../tools/duml/perma_root_fast.py) places 4 hook filenames (`ktop.log.9999901..04;x=${PATH:0:1};sh ${x}data${x}dji${x}boot-adb.sh`) into all 4 `/blackbox/system/sys_perf/{0..3}` directories (since the compressor's `[count-4, count-3)` window requires ≥4 files). Kill switch: `touch /data/dji/perma_off`.
- **Host auto-root daemon:** [`tools/root/n3_auto_root.sh`](../../tools/root/n3_auto_root.sh) monitors USB for `2ca3:0020` without ADB, configures the RNDIS route (`192.168.60.1/32` → `192.168.60.2`), and invokes `exp_blackbox_rce.py --cmd "foo;sh /data/dji/boot-adb.sh"`.

---

## 2. Hard Constraints on N3

| Surface | Policy / State | Consequence |
|---|---|---|
| `/system` | `dm-verity` mode 2 (`restart_on_corruption`) | **Never write `/system`.** |
| `boot` cmdline | `mp_state=production`, `secure_debug=0` | `setup_usb.sh` always boots without ADB until triggered post-boot. |
| `su:s0` vs `dji_services` | Enforcing SELinux | `su:s0` can execute from `/data/local/tmp/`, whereas `dji_services` can write flat `/vendor/*.so` files (via `tools/root/vendor_push.py`) and flush `/dev/unrd`. |

---

## 3. Vendor `.so` `DT_NEEDED` carrier survey (2026-12-08)

**Reassessment, 18 December 2026.** The original N3 survey did not
find a loader edge. Two later reports cover firmware 0900, build 29024:

- A [single-unit compatibility report](https://github.com/tinkerglass-org/tinkerglass/blob/e4408c672085e3e9e32d95011f2f15edf81969d3/docs/safety.md)
  describes a vendor-library integration and three successful cold starts.
  Uninstall, web installation and other devices were outside the trial.
- A [separate boot lifecycle report](https://github.com/raven-analog/raven/blob/e411663bcc9d41129eede4f6e5df1ef04aa383ee/docs/N3-PORT.md)
  records a service starting after a cold boot and successful return to
  the stock receiver. It describes saved state under `/cache`. That
  observation does not identify a library loader.

Both are external results. OpenDJI has not reproduced either in this
review. Retain the December 8 observations below as a snapshot. Static
imports alone cannot rule out indirect loading. The distinction matters
for firmware integrity checks and recovery planning.

- `/vendor/lib64/` contains a single file, `gps.default.so` (`130,936 B`, `u:object_r:vendor_file:s0`).
- No loader edge was found by the following checks on `fw 0900`: the literal string `gps.default` appears in no file under
  `/system/bin`, `/system/lib64`, `/vendor/lib64`, or `/data/dji` (on-device grep); no decompiled
  N3 `0900` binary imports `hw_get_module` (implementation only, in `libhardware.so`, probing
  `/odm/lib64/hw`, `/vendor/lib64/hw`, `/system/lib64/hw` — none of these directories exist on N3);
  `dji_sys` contains zero `dlopen` calls.
- GNSS is reached through a kernel node instead: `dji_sys` `gnss_enable_loop` calls
  `duss_hal_device_open("/dev/gps_dev", ...)` (decompiled source path
  `device/dji/e3t/e3t_zv300/source/system/product.c`). This identifies one GNSS path. Other consumers were outside that trace.
- `dji_glasses` (`26` `DT_NEEDED`) links only `/system/lib64` libraries (`libduml_*`, `libew_gls.so`,
  `libapp_util.so`, ...); `/system` is `dm-verity` (§2), which limits changes to those direct dependencies.
- Window analysis for any future carrier: N3 `gps.default.so` `.dynstr` has zero slack; the largest
  `DT_NEEDED` string `libduml_util.so\0` (`16 B`) would swap byte-exact to `libodji_boot.so\0`
  (`16 B`) if a boot-loaded vendor library ever needs a module.
- Remaining cold-boot surfaces probed 2026-12-08 (all negative for code persistence):
  - `env` partition (`/dev/block/by-name/env`, UNR0): keys are A/B slot bookkeeping only —
    `boot_partition{1,2}.slot`, `uuid`, `slot_{1,2}.system_{new,zero}_ranges/sha1`,
    `status_bootable`, `status_successful`. No exec paths, no flags init acts on beyond slot
    selection; both system slots are signed and dm-verity protected.
  - `/cache` (`cache_file:s0`): the survey found the following markers — `init_part_done`, `upgrade_info`,
    `upgrade_info_temp`. `init_part` (`/sbin/init_part`, oneshot, runs as `u:r:shell:s0`)
    writes the done marker; `upgrade_info` is read by `libupgrade_common.so` and gated by
    `dji_fw_verify` signature checks.
  - `/data/property/` (persistent properties): `system_data_file`, inaccessible to both
    `su:s0` and `dji_services`.
  - `sys_perf` hook correction (live, 2026-12-08 cold boot): with hook filenames armed in the
    sys_perf directories by `perma_root_fast.py`, the unit came up from a cold boot with ADB
    root **without any host-side trigger** — hook files survived the rotation-clear in the
    non-active directories and executed `boot-adb.sh` during early boot. The intro item 3
    conclusion ("cold reboots require a host-side trigger") holds only for a single-directory
    arming; the all-4-dirs arming re-roots automatically.
- Inactivity → USB suspend mechanism (live-observed + static, 2026-12-08): the goggles drop
  ADB/USB after ~5 min without recognized user input. `dji_sys` `ac103_gui_info_callback`
  receives GUI state 0/1; state 0 → `DAT_002a0a5c = 2` → `ac103_usb0_into_suspend(1)` (USB
  suspended, ADB lost), state 1 → resume. Framework `input keyevent` and kernel-level
  `sendevent` `KEY_UNKNOWN` (240) presses on `/dev/input/event0` + `event3` do **not** reset
  the GUI idle counter (pokes ran every 4 min; drop still occurred). Candidate fix:
  spoof the gui-active state toward `dji_sys` via `duss_event_shell` `msg_send` — pending.
  **Chain fully resolved later the same day (G3 fw 1400 decomp + live):** the suspend
  terminates in `sys_ac103_usb_control` → `system("echo %d > /sys/class/typec_usb_%d/typec_usb/otg_state")`
  — the ADB drop is a **sysfs otg_state write**, nothing deeper. Node confirmed live on
  G3: `/sys/class/typec_usb_0/typec_usb/otg_state` = `3` while ADB is alive. Countermeasure
  shipped as `tools/keep_awake.sh` (`vibe/keep-awake`): captures the working state at
  start and restores it on change every 2 s — no bus publishing, no idle counter needed.
  The `gui_user_status` publisher itself remains unidentified (not in `dji_sys`, `dji_glasses`
  or `libew_gls`; five platform variants ac103/ac202/ac203/ac205/hg212 register the same
  subscription). Also note: on-device `toybox grep -a` on binaries **under-reports** (it
  returned 0 for strings that exist — `gui_user_status`, `duss_ps` in the pulled G3
  `dji_sys`); string checks on firmware binaries must run on the host.
- Auto power-OFF (second idle stage, observed live overnight 2026-12-08→09: inactivity
  beep, then the unit fully powered off — it also explains a unit "vanishing" from the
  USB bus). Path: dji_sys charger/RTC state machine (`ac103_rtc_state_change`,
  `ac103_enable_rtc_timer` — hardware RTC timer "system_rtc_timer", 60 min re-arm in
  active/charging states, 5 s grace elsewhere) → `ac103_enable_shutdown_lock` +
  `ac103_shutdown` thread → `property_set("dji_sys.shutdown", ...)`. **Built-in opt-out:**
  `ac103_shutdown` first calls `duss_access_file("/data/sysmode/ac103_disable_shutdown")`
  and returns early when the file exists — same for `ac103_enable_shutdown_lock`. Both
  call sites are the only ones, so manual power-off is unaffected. The marker persists
  in `/data` across reboots. Strings confirmed in the G3 fw 1400 `dji_sys`
  (`ac103_disable_shutdown` ×1, `dji_sys.shutdown` ×3). `keep_awake.sh` arms the marker
  + holds `otg_state`, covering both idle stages. The beep itself is played upstream
  (GUI/MCU) and still occurs; only the power-off act is neutralized.
