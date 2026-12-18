# Goggles 3 — the MB route map from `/system/etc/dji.json`, and duss_shell status

**USB ownership, 18 December 2026.** A [G3 1600 hardware report](https://github.com/tinkerglass-org/tinkerglass/blob/6c90b39084b847f6fc6749ac7778dea7add389be/docs/safety.md)
distinguishes the external USB-C controller from the internal receiver
host. Even a debug register read on the idle external controller reportedly
caused a bus fault when its clocks were gated. Avoid controller debugfs
probes. Coordinate USB mode ownership and restoration with the active
display session. The [storage notes](https://github.com/tinkerglass-org/tinkerglass/blob/e3198e51720973eda132cb3109c31e0644e787f3/docs/architecture.md)
also distinguish USB enumeration from SD export. The stock volume manager
checks for the mass storage function before assigning the card.

[Jump to G3 USB observations](#g3-usb-observations)

Second live G3 pass (2026-12-11, same evening as [g3-usb-duml-and-duss-shell](g3-mb-route-map.md#g3-usb-observations)).
Goal: find the G3 host-id map that the first pass proved must exist (every N3
address answered `status=255` on MI1). Found it — it lives as JSON on the AP.

## Where the map lives

`/system/etc/dji.json` (213 535 B) carries **19 `mb_route_table` blocks**, one
per service section (`glass_service`, `system_service`, `amt_service`, …, 
`gfsk_agent_service`). `duml_googletest` names the parser entry:
`duss_mb_create_route_table(json_path, domain, role, …)` — the service sections
of dji.json are the domains, the keys under `mb_route_table` are the roles.
`/system/etc/process.json` is only the *googletest* config (test hosts
`0x1e6x`); the production tables are in dji.json.

`duss_shell config <config_id> <target_mid> <target_host> <service> <role>`
accepted the real pairs (`glass_service/gls_sdr`, `test/diag`) and the MB
mach_id/host_id fell out of its flock path: **glass AP = machine `0x900`,
host id = `<domain_base> | role_index`** (glass `0x1c00`–`0x1c07`).

## G3 host-id domains (from the tables' peer keys)

| base | domain | hosts seen |
|---|---|---|
| `0x00` | whoami | 0x00 |
| `0x10–0x18` | camera | 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18-dummy, 0x19-dummy |
| `0x20–0x27` | mobile (app) | 0x20, 0x21, 0x25, 0x27 (variants `20v1`, `20hp`, `20v2`) |
| `0x30–0x36` | flight | 0x30, 0x35, 0x36 |
| `0x40–0x42` | gimbal | 0x40, 0x41, 0x42 |
| `0x50` | cboard | 0x50 |
| `0x60, 0x65` | **rc** | 0x60 (idx 0), 0x65 (idx 5) |
| `0x80–0x88` | ve_air | 0x80–0x84, 0x85, 0x86, 0x87, 0x88 |
| `0x90–0x97` | vt_air | 0x90, 0x95, 0x97 |
| `0xa0–0xa2` | **pc** | 0xa0, 0xa1, 0xa2 |
| `0xd1–0xd5` | ve_gnd / vt_gnd | 0xd1, 0xd4, 0xd5 |
| `0xe0–0xe7` | vt_gnd | 0xe0, 0xe1, 0xe3, 0xe4, 0xe6, 0xe7 |
| `0xf0–0xf3` | s_to_p_air | 0xf0, 0xf2, 0xf3 |
| `0x110–0x117` | mvision | 0x110, 0x113, 0x116, 0x117 |
| `0x120–0x124` | bvision | 0x120, 0x121, 0x124 |
| `0x170, 0x174` | misc | 0x170, 0x174 |
| `0x192` | imu | 0x192 |
| `0x1b0–0x1b1` | wifi_gnd | 0x1b0, 0x1b1 |
| `0x1c0–0x1c7` | **glass (AP)** | 0x1c0–0x1c6 (+ `1c1v2`, `1c7`) |
| `0x1d0–0x1d7` | blackbox | 0x1d0, 0x1d2, 0x1d7 |
| `0x1e0–0x1ea` | test | 0x1e0–0x1e4, 0x1e6–0x1ea |

This replaces the N3 map (`glass 0x1c`, `sys 0x3c`, `hdvt_gnd 0x0e`, `sdrs 0x8e`,
`wlm 0xee`) — the G3 widened every id to `<domain_base>|<role_index>`.

## Service → role → self-host (who is who)

| service (dji.json key) | role | self host |
|---|---|---|
| glass_service | gls_sdr | 0x1c00 |
| system_service | system | 0x1c01 |
| amt_service | AMT | 0x1c02 |
| upgrade_agent_service | pango_upgrade | 0x1c03 |
| sec_service | SEC | 0x1c04 |
| upgrade_service | sec_upgrade | 0x1c05 |
| ar_home_service | ar_home | 0x1c06 |
| media_service | media_server | 0x1c07 |
| camera_service | camera / body_cpu / disp_vtx_fsm / imu_data / camera_wl / disp_lcdc0_vtx_fsm / liveview_observer / vision_observer / rcam / camera_test / rcam_tld | camera idx 0/4/5/6/7/3/64/65/66/67/68 |
| wl_manager_service | wl_manager | vt_gnd idx 7 |
| sdrs_agent_service | sdrs_agent | vt_gnd idx 4 |
| gfsk_agent_service | gfsk | vt_gnd idx 3 |
| lte_service | lte | vt_gnd idx 6 |
| network_service | wms_local / sw_monitor | wifi_gnd idx 0/1 |
| blackbox_service | blackbox_local | blackbox idx 2 |
| charger_service | charger_local | cboard idx 0 |
| dcs_service | dcs_local | misc idx 4 |
| test | diag / diag2 / disp_auto_test / media_player | test idx 7/8/6/3 |

**The RC is MB host `0x60`** (plus `0x65`). It appears as a peer in `AMT`,
`sec_upgrade`, `sdrs_agent`, `diag`, and `gls_sdr` tables — on the goggles the
RC-N3/Motion 3 traffic surfaces as MB messages to/from host `0x60`, one DUML
hop away from `vt_gnd` (sdrs/gfsk/wl_manager).

## duss_shell: two of three locks opened — and the third root-caused

1. **Route table / service-role check — OPEN.** Real pairs from the map pass
   `duss_mb_create_route_table` (`test/diag` → self host `0x1e07` confirmed in
   its flock path). Arbitrary pairs fail `-1001` at table creation.
2. **`/tmp` write hardening — OPEN via LD_PRELOAD.** The G3 kernel refuses the
   su domain every write to `/tmp` (touch, mount-over, `setenforce 0` — all
   denied; a DJI-custom LSM, everything still reports `u:r:su:s0`). 
   `tools/controllers/flock_redirect.c` is a syscall-only LD_PRELOAD stub
   (bionic-trap rule: no stdio/pthread/dirent) rewriting `/tmp/…` → 
   `/data/local/tmp/…`; built with the NDK in `opendji-mods-builder`:
   ```sh
   docker run --rm -v "$PWD":/src -w /src opendji-mods-builder \
     aarch64-linux-android28-clang -O2 -Wall -fPIC -shared \
     -o flock_redirect.so flock_redirect.c
   adb push flock_redirect.so /data/local/tmp/
   LD_PRELOAD=/data/local/tmp/flock_redirect.so duss_shell …
   ```
   With it, `lock_client`/`unlock_client` succeed — no more Permission denied.
3. **`rmlsync` channel attr — schema derived, loader patched, event client still `-1001`.**
   Full chain from the Ghidra decompilation of `duss_mb_load_channel_attr`
   (the firewall part is a *separate*, optional step — its absence only logs
   `get firewall channel filter fail` and init continues):
   - The rmlsync attr comes from **dji.json → top-level `mb_channel`** — which
     the stock G3 dji.json **lacks entirely** (hence the warning in every
     process, googletest included). Schema:
     ```json
     "mb_channel": {
       "rml_sync_channel": [            // 1–5 entries, each an object
         { "name": "rml_local",         // string, any
           "channel": "local",          // duss_parse_channel_id name table:
                                        // local=0 ip=1 wl=2 uart=3 i2c=4 spi=5
                                        // can=6 adb=7 hpi=8 usb=9 iap2=10
                                        // icc=11 netlink=12 bulk=13 …
                                        // id & 0xfe must be ≤ 0x11
           "attr": { "rml_sync": {
             "host_id": "0x1c01",       // hex STRING (strtol 16) — "ap host"
             "enable_topo_sync": 0,     // NUMBER (cJSON type 8), boolean fails
             "edge_trigger": 0 } } }    // optional number
       ],
       "channel_list": [                // common attr, same file
         { "name": "local", "channel": "local", "attr": {} }
       ]
     }
     ```
   - Since `/system` is read-only, `flock_redirect.c` now also rewrites
     `/system/etc/dji.json` → `/data/local/tmp/dji.json` and
     `/system/etc/router.json` → `/data/local/tmp/router.json`; a copy of
     dji.json is pushed with **four additions the stock G3 file lacks**
     (each found by decompiling the next failing parse):
     ```json
     "mb_channel": { … }                    // schema above — rmlsync attr ✅ loads
     "process": { "duss_shell": {           // self_lib domain is REQUIRED
        "log": {"default_level": "debug", …}, "self_lib": [] } }
     "host_id_maptable": {"target_map": []} // duss_mb_hostid_map_rule_parse ✅
     "usbaoa_devs_array": []                // TOP-LEVEL (not in router_control!)
                                            // duss_mb_route_switch_init ✅
     ```
     Live result: every config-stage error is gone — RS parse succeeds,
     router comes up, `field router is not active` (tolerated, needs
     `/system/etc/router.json`, stub ships a `{}`).
   - `duss_event_create_client` still returns `-1001`, now with the full
     chain visible at debug level: `[MB_DIAG] mb_diag_shm_create() failed!` →
     `shmget() failed! key: 0xda000000, size: 4208640, error: Permission
     denied` → RS route-control task exits → `duss_mb_create_client() error:
     -1001`. Root cause isolated with a dedicated prober
     (`/data/local/tmp/probe_ipc`, NDK build): **every** shmget variant on
     key `0xDA000000` returns EACCES from the adbd-spawned context, and
     `connect()` to the live `@/duss/mb/<host>` abstract sockets returns
     ECONNREFUSED even though `/proc/net/unix` lists them. Combined with:
     `ps -A` shows **zero DJI services** while load average sits at ~11 —
     the DJI service suite runs in SELinux domains that DJI's hardened LSM
     hides from the `u:r:su:s0` context (ps, `/sys/fs/selinux` itself,
     `setenforce`, domain transitions via `/proc/self/attr/current`, and
     service SysV shm / unix-socket connects are all denied). The goggles
     rebooted ~22:19 this evening (uptime 52 min at probe time).
   - Consequence and path forward: duss_shell cannot work from the adb
     namespace by configuration alone — the boundary is the LSM, not the
     config. Escape route: execute inside a *service* domain using the
     proven service-context code-exec vectors (dji_blackbox
     `md_upgrade.zip` → `upgrade_script.sh`, or `agent_internal_script_upgrade`
     → `/data/upgrade/temp.zip`; both run as root inside service-born
     processes, on the far side of the LSM line). A bridge daemon launched
     that way could own a `@/duss/mb` socket / attach the shm and proxy
     duss_shell's requests, or run capture directly.

## The two USB compositions and the toolya switch (live, 23:24–23:50)

Replugging the goggles produces a **full reboot into a second composition** —
the "PC/service" mode:

| | composition (2ca3:0020) | interfaces |
|---|---|---|
| PC mode (after replug) | IF0 BT-radio (224/1/3), IF1 CDC-data, **IF2 mass-storage** (8/6/80), **IF3–IF7 vendor ff/43/01** — MI3–MI7, **MI4 = bulk 0x04/0x85** | no ADB |
| after toolya (`adb_enable.py --send --yes`) | IF0 CDC-ctrl, IF1 CDC-data, IF2 **ADB** (255/66/1) | **no MI04** |

- The toolya scan ran clean on MI4 in PC mode: replies from `0xbc` (identity)
  on cmd `07/60`, ACKs from `0x1b` on `07/62`/`07/63`, and the disconnect
  success signal came after `07/65` — the unit **rebooted** (uptime 3 min at
  first contact) into the CDC+ADB composition with root ADB
  (`uid=0, context=u:r:su:s0`).
- The LSM hiding survives this boot: 286 threads but only base-Android
  processes visible in ps; the pigeon reporter (pid 330) and friends stay
  hidden. MI04 is gone again, so the blackbox-RCE-over-MI04 route must be run
  **in PC mode before the toolya ADB-enable** — that ordering is the next
  bench step.
- Gotcha: interface class tuples from pyusb print **decimal** — vendor
  subclass `0x43` shows as `(255, 67, 1)`. An interface edited to match
  `0x67` (103) never matches.

## On-device disk logs — the hidden services' output is readable



While the LSM hides the service *processes*, it does not hide their **disk
logs** under `/blackbox/system/` (all readable over adb):

| file | tag(s) | content |
|---|---|---|
| `system.log` (26 MB, live) | DUSS48/6C/6F/70/73/… | every service: blackbox, pigeon→wlm reporter, gfsk_agent, HdvtManager, wl_mgr |
| `upgrade.log` (live) | DUSS63 | the upgrade center's full compatible-check cycle |
| `df00/dfall00.log`, `kmsg.log`, `lk_log_*.log` | kernel + bootloader | die/USB events incl. the uevent stream |
| `/blackbox/flight0108/sdrs/S2Whole-*.log`, `diag/*.log` | SDR die | **the Sparrow2 die is alive inside the goggles and logging** |

Three live facts from the logs (23:02–23:21):

- `DUSS63 upgrade_device_register: "log_timeout: register to (null)
  successful, register to app & pc failed..."` every 20 s — the upgrade
  center waits for a mobile-app/PC client to register. That client channel
  (MB hosts `0x20`/`0xa0`) is our trigger path for the upgrade-sink vectors —
  reachable only from across the LSM line or via a real DJI host tool.
- `DUSS6F gfsk_agent: gfsk_link_mgr_query_peer_rc_info` every 1 s — the RC
  peer polling is **armed and waiting**; when RC-N3/Motion 3 powers on, its
  link events land in `system.log` (watch with `tools/controllers/rc_watch.sh`).
- `DUSS6C report_pigeon_state_2_wlm: state = 0` every 1 s — "pigeon" is the
  motion-controller state reporter on the goggles side; state 0 = no
  controller. The pid behind it (10337) is also the SysV shm creator — a
  hidden service that respawns (churn 10337→13251).

`tools/controllers/rc_watch.sh` tails both logs for RC/pigeon/pairing events
into `/data/local/tmp/rc_events.log` for the bench pass.

## Host-side MI1 still rejected — interpretation update

`get_version` from source `0xa0`/`0xa1` to all glass roles still answers
`status=255`. Combined with the map: the MB's 16-bit host ids do **not** pass
through the 8-bit DUML v1 header directly — the USB pipe is fronted by
something (duss `pc` client stack) that owns its own framing/ids, or the wire
ids are the low bytes with a machine byte elsewhere. Capturing *real* pc↔glass
traffic over MI1 (passive listen while a DJI PC tool talks to the goggles)
would give the true wire format; that needs a passive listener run, not more
guessing.

## This unit's boot state (evening 2026-12-11, after 22:19 reboot)

Context for everything above — the unit is not in its healthy steady state:

- Boot reason `persist.sys.boot.reason = reboot,sysmode`; `dji.goggles.mode =
  released`, `ro.bootmode = normal`, product string `Android NATIVE on E3T`.
- The repo's own `s2_sdr_daemon` (installed on the goggles by the earlier SDR
  sessions) ran **on-device, init-respawned, crash-looping in D state**
  (`usb_start_wait_urb`) — keeping load average at ~11. It died on its own at
  ~23:13 after the kill attempt; the Sparrow2 die flapped past the host once
  as `2ca3:1020` and re-enumerated back.
- After the daemon died the visible process list stayed at 16 base-Android
  processes with load ~11 — the DJI services keep running hidden (LSM) rather
  than absent.
- **Reboot is denied from this context**: `adb reboot` fails, `/system/bin`
  has no `reboot`, `setprop sys.powerctl` is denied — part of the same LSM
  wall. Only a physical power cycle (or a vector from inside a service
  domain) can restart the unit.
- The RCE/rebuild vectors that need the MI04 composition (ff/43/01, bulk
  0x04/0x85 — toolya `adb_enable.py`, `exp_blackbox_rce.py`) have no such
  interface in this boot's USB composition (CDC + ADB + ff/42); the
  composition depends on boot state and root mode.

## G3 USB observations

### Goggles 3 — USB composition, DUML-on-MI1, and the on-device DUSS tooling

First live hardware pass on the **Goggles 3 (ZV902)** unit (2026-12-11, evening).
Everything here was done with the unit in its stock composition over the PC USB
link, plus a rooted ADB shell that was already in place. No write command was
sent to any DJI device; the only state created is `/data/dji/duss_shell.conf`
on the goggles, written by the goggles' own `duss_shell config` subcommand.

#### Live session state

- `adb shell id` → `uid=0(root) ... context=u:r:su:s0` — the perma-root from the
  earlier pass is still in place across the reboot that separated sessions.
- `getprop`: model `Android NATIVE on E3T zv902`, incremental `32055`.
- Host gotcha worth keeping: this desktop's `adb` on PATH inherits an AppImage
  `libstdc++` environment that crashes it (`GLIBCXX_3.4.32 not found`). Run
  every adb call through `env -i PATH=/usr/bin:/bin adb ...` — the daemon then
  starts fine and the device is listed as `987654321ABCDEF`.

#### G3 stock USB composition (2ca3:0020)

`rc_usb_probe.py list` against this unit:

| IF | class | endpoints | role |
|---|---|---|---|
| 0 | 02/02/01 (CDC ctrl) | int 0x82 | control |
| 1 | 0a/00/00 (CDC data) | bulk OUT 0x01, IN 0x81 | **DUML pipe** (binds host-side as `/dev/ttyACM0`) |
| 2 | ff/42/01 | bulk OUT 0x02, IN 0x83 | **ADB** (Google ADB class; answers only while the adb server holds it) |

This differs from the N3, whose DUML lives on MI4 (bulk `0x04`/`0x85`). On the
G3, MI2 is not a vendor interface at all — it *is* ADB, which is why probing it
with DUML handshake frames (rc_usb_probe default pick) answers silence.
`rc_usb_probe.py` needs `--iface 1` for the G3, and its `pick_interface`
skips class `0a` when auto-picking, so the auto-pick can never find the G3
DUML pipe without the flag.

A 6 s passive listen on `/dev/ttyACM0` with the goggles idle produced zero
bytes — the pipe is quiet unless something is talking on the MB.

#### MI1 speaks DUML v1, but with a different route map than the N3

Using the repo's `duml` package with `UsbTransport.find(iface=1,
ep_out=0x01, ep_in=0x81)` (scratchpad one-off `probe_g3_if1.py`):

- `get_version` (00/01, source 0x2a) to every N3 target in `KNOWN_TARGETS`
  (0xBC, 0x3C, 0x1C, 0x1F, 0x5C, 0x9C) returned a **valid DUML v1 frame with
  `status=255` and empty payload** for every target — the device parses our
  frames and answers, it just refuses them all.
- Reading: the codec and framing are the same as the N3's, but the G3's
  host-id/route map (or the source address 0x2a) is not. The N3 answer-behaviour
  note still holds — the device answers even when rejecting, which keeps the
  interface usable for enumeration.

Open question: find the G3 route map. It is not a file under `/vendor/etc` or
`/system/etc` (only GNSS `config.xml`, engpc channel/device confs, selinux…),
so it is most likely compiled into the DUML service binaries or lives on
another machine in the duss domain.

#### duss_shell exists on the G3 — the MB debug console is on-device

`/system/bin/duss_shell v0.0.1-test` prints a help menu with:

```
config   config_id(hex) target_machine_id(hex) target_host_id(hex) my_service_name(string) my_role_name(string)
dump     [config_id] dump [params]
ping     [config_id] [target_machine=(hex)] host_id=(hex) length=(dec) count=(dec) interval=(dec)
log      [--debug|--v1|--format|--level] enable|disable|get|set...
stat     [--show|--reset] [send|recv|forward]
capture  [--add|--del|--set|--list] [module=(hex) mode=(1:send 2:recv 3:forward) msg_id|send_host|rec_host=(hex)]...
route_control  item_target=(hex) item_index=(hex) enable|disable
msg_send [config_id] [target_machine=(hex)] host_id=(hex) cmd_set=(hex) cmd_id=(hex) [s] [r] [data=(hex)] [count=(dec)]
trans_heartbeat / asym_ping / async_ping
```

`ping`/`capture`/`stat` are exactly the primitives needed to map the G3
host-id space and passively sniff MB traffic (e.g. while a controller pairs).

Also present in `/system/bin`: `duml_googletest` (its symbols name the whole
MB route-table machinery: `compare_route_table`, `compare_mb_route_item_attrib`,
`duss_mb_set_rml_test_signal`…), `sdr_shell`, `dji_sdrs_agent`, `dji_wlm`,
`wlm_mid_info_dump`, `wlm_share_info_dump`, and engineering configs under
`/vendor/etc/engpc/{chnl,dev}` (`pc.conf`, `cp.conf`, `ap.conf`, …).

##### Why duss_shell init fails today

With no saved config it loads a default (`loadDefault: host_id = 0x1c01` —
note the 16-bit host form) and still fails. With a config saved
(`duss_shell config 0x0 0x0 0x1c duss_shell test`, persisted to
`/data/dji/duss_shell.conf`) every command gets further but dies at:

```
DUSS44 : Can't get mb_channel, the rmlsync channel attr is not enabled
init:291: duss_mb_create_route_table error: -1001
```

i.e. the shell's `my_service_name`/`my_role_name` pair must exist in the
compiled MB route table — arbitrary names (`duss_shell test`, `glass GLASS`,
`dji_arhome main`, `duss_event_shell shell`) all fail the same way. The
strings in `libduml_frwk.so` confirm the lookup shape:
`Can't find MB route table role %s/%s!`, `Parsing rt table error for domain:
%s role: %s!`. Next step is to read a real service/role pair out of a service
binary or its config source, then duss_shell's `capture`/`ping` become the
fastest way to enumerate the G3 MB.

#### Where this leaves the controller plan

- The goggles' USB side is confirmed live-probeable with existing repo tooling
  (with `--iface 1`), and MI1 is a real DUML v1 endpoint — once the G3 host map
  is known, `rc_usb_probe listen` and the duml client apply unchanged.
- `duss_shell capture` (recv mode) on the goggles is the natural next capture
  point for RC/Motion traffic — it sits *inside* the MB, no LD_PRELOAD needed,
  but requires unlocking the route-table role check first.
- RC-N3/Motion 3 were neither USB-present nor visible in the goggles' BT/input
  state during this pass; their own entry points remain unprobed until a
  controller is put on the bench.
