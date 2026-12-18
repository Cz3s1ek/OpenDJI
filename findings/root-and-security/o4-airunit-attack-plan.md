# O4 Air Unit / O4 Air Unit Pro — root attack plan

**External evidence, 18 December 2026.** A [ZA530 compatibility report](https://github.com/tinkerglass-org/tinkerglass/blob/54580352ef7a42bbf03ff796253b9d0e5a184f7e/docs/safety.md)
covers firmware 01.00.0400, build 29696. It reports device identification
and session access on hardware. The runtime lifecycle and platform planner
were host-tested. On-device runtime, mode switching and boot start remain
outside that validation. Do not extrapolate to the Pro. The status below
covers OpenDJI's own work.

Target: the air side of the O4 generation (DJI O4 Air Unit, O4 Wide Air Unit, O4 Air Unit Pro).
Everything we own boots goggles; this plan moves the same toolkit to the two air units on the bench,
whose USB pipe turns out to be byte-identical to the goggles' PC mode.

Status: ⚠️ **plan + tooling only.** Nothing in this document has been executed against air-unit
hardware yet. One repo tool was generalized for the air-unit address (`exp_blackbox_rce.py --src/--dst`).
Line-level facts below carry a confidence marker: ✅ measured/primary source · ⚠️ single public
claim, unreproduced here · ❓ open.

---

## 1. Targets and naming

| Retail name | Internal module (inferred) | Retail fw (2026-07-02 RN) | Notes |
|---|---|---|---|
| DJI O4 Air Unit / O4 Wide Air Unit | `za530` ("lite" in DJI's own pigeon naming) | `01.00.0400` | one firmware covers both SKUs |
| DJI O4 Air Unit Pro | `za5305` (`za530_pro`) | `01.00.07.00` | 1200 mW TX level, microSD, antirollback on recent builds |

Evidence: `DJI_O4_Air_Unit_Series_Release_Notes` (2026-07-02) lists those versions; Assistant 2 packages are
named by module, e.g. `za530_0802_v10.00.14.45_20250528.ar0.pro.fw.sig` and
`za5305_0802_v10.00.16.20_20260313.ar2.pro.fw.sig`. Module `0802` is the air-side E3T system module —
the same role the goggles' `2805` plays (goggles stage `zv902_2805_v10.00.62.24_…ar0.pro.fw.sig` in
`/data/upgrade/device_info.json`). ⚠️ for the `za530` ↔ "O4 Air Unit" mapping; confirm from the unit's
own identity XML before trusting it (§4.2).

The air units have their own filings, and they are **not** the SDR-2 radio plan: `SS3-DF3L290424`
(O4 Air Unit, model `DF3L2904`, granted 2024-11-29) and `SS3-DF3P290424` (Pro, `DF3P2904`, 2024-12-06),
both 15E only — 5.1 G `5157–5245` and 5.8 G `5730.5–5844.5`, **no 2.4 GHz, no DFS**, bandwidth modes
**10/20/40/60/80 MHz** on a 1 MHz grid, `0.042 W` (Air Unit, 1TX/1RX, single I-PEX antenna, 1.5 dBi) and
`0.085 W`-class (Pro, 2TX/2RX, circular-polarisation antenna, −0.5/+0.5 dBi). So the "SDR Transmission 2
is an O4 air unit inside" claim is about the **SoC/board**, not the RF contract: `2ANDR-DST2501` adds
2.4 GHz, the two DFS bands, and four antenna ports on top of the same silicon. Do not use the DST-2
tables as O4 truth — use the SS3 test reports (UL `4791502181-1-RF-1` / `-5-RF-1`).

The 60/80 MHz modes are the interesting delta: our goggles' L1C table stops at `bw_code 6`
(61.44 MSPS = 40 MHz), so an O4 air unit must carry at least one more code. That alone justifies the
effort — it is the missing piece behind the manual's "60 MHz with Goggles 3" note.

## 2. Established interfaces

| Surface | Fact | Status |
|---|---|---|
| Silicon | main SoC **`E3TB`** (house-marked BGA, metallised die) + radio SoC **`S2BH / V20R01 2415 / P44W7.00`** (S2/"Sparrow 2" family) + **CXMT `CXDB3AAM`** DRAM; the Pro board carries the same trio. No discrete eMMC/NAND/UFS is visible on either side of either board — flash is PoP-stacked or under the shield, so storage stays unknown until teardown | ✅ (FCC internal photos, public since 2025-05/06) |
| Power | the unit is **not USB-powered**: DC `3.7–13.2 V` (Air Unit) / `7.4–26.4 V` (Pro) arrives on the 3-in-1 cable; USB-C is the setup port only | ✅ (grant + manual) |
| USB | `2ca3:0020`, `bcdDevice 0x0504`, config string `rndis,mass_storage,bulk,acm`; vendor bulk `ff/43/01` on **interface 4, EP 0x04/0x85** — the same DUML pipe as the goggles' PC mode | ✅ (capture by third party; identical to our goggles transport) |
| No ADB, no ACM shell | stock composition carries no `adb` function; `adbd` exists on the rootfs but is not started | ✅ / ⚠️ |
| Firmware update | DJI Assistant 2 (Consumer Drones Series) over that USB-C port; radio-mode/region also set from there | ✅ (manual §2.1/§4.3) |
| Serial | the 3-in-1 cable exposes `UART RX/TX` (MSP DisplayPort to a flight controller, 0–3.3 V) — a UART into the unit, but not a shell | ✅ (manual §4.5) |
| Firmware container | `IM*H` v2, type `E3T`, auth `PRAK`, enc `UFIE`, one chunk, RSA-3072 signature; payload fully encrypted (7.95 bit/byte, no magic) — no public extractor, published `PRAK-2021-09`/`UFIE` keys fail | ✅ |
| Package host | `mydjiflight.dji.com` (`/getfile/getallfile`, `/download`, `/firmware`) serves packages without a login | ⚠️ one source |

Consequence: we can talk to the air unit with `tools/duml` unchanged — only the DUML destination changes.

## 3. Attack surfaces, ranked

### A. `dji_blackbox` `19/31` over USB — one frame, already proven on goggles
`bb_event_cb_log_export_ext` builds `"busybox df | grep <attacker string>"` and runs it in `system()`.
The goggles entry is `src 0x0a → dst 0x5d`; the O4 air unit reportedly answers **dst `0x1D`**
(`za530`, fw `0100`–`0400`, root as `u:r:dji_services:s0`). Payload, reply codes (`00`/`d7`/`e0`/`e8`)
and the USB pipe are unchanged. ⚠️ single public claim; the code, addresses and payload layout are
byte-for-byte consistent with what we measured on the goggles, which is why it heads the list.

Wire-address math cross-checks it: `packid = ((index & 7) << 5) | (machine & 0x1f)`, so the air router's
`0x1d00` blackbox host is `0x1D`, `0x0801` is `0x28`, `0x0802` (upgrade centre) is `0x48`, `0x0803`
(serial) is `0x68`, `0x1f00` is `0x1F`, `0x0f00` is `0x0F` — matching the third-party capture, which
noted `0x28`/`0xe0` re-routing to `08:01`.

### B. Goggles-as-router (no cable to the air unit)
The G3's `dji.json` (live pull, `fw 01.00.14.00`) carries air-side routes, so a rooted goggles can
address the air unit over the link:

| pack-id | target | index | channel | where |
|---|---|---|---|---|
| `0x82`, `0x86` | `ve_air` | 2, 6 | `bulk` | `system_service/mb_route_table/system` |
| `0xf2` | `s_to_p_air` | 2 | `bulk` | same |
| `0x81`, `0x95`, `0x97` | `ve_air`, `vt_air`, `vt_air` | 1, 5, 7 | `wl` | `lte_service/mb_route_table/lte` |
| `0xe0`, `0xe1`, `0xe2` | `vt_gnd` | 0, 1, 2 | `bulk` | `system_service` (ground end of the same link) |

`sub_devices/eagle` in the same file confirms the air-side personality (`eagle` = E3T air subsystem,
`gfsk_agent_host_id → vt_gnd/3`). This is the fallback if the wired path is gated, and the only route to
a *linked, flying* air unit. Note the G3's current boot already refuses our in-context vectors — reaching
the air unit through the goggles assumes a boot state where `duss_shell`/`mb_ctrl` still work
(see `g3-mb-route-map.md`).

### C. Update chain
`0x0802` is the air-side upgrade centre; the USB update sequence observed in captures is
`00/83` enter upgrade → `00/84` announce+size → `00/85` flash — i.e. plain DUML file transfer to a
service that then writes flash. Two sinks already proven on the goggles are worth probing on the air
side once a service-domain shell exists: `swarm_md_upgrade_task` (`/blackbox/system/md_upgrade.zip` →
`upgrade_script.sh` as root, no signature check) and `agent_internal_script_upgrade`
(`/data/upgrade/temp.zip` → `tar -xvf` → `upgrade.sh`). The air unit links `libeagle_md_up.so`
(per its `cfg.sig`), which is the same family of code path.

### D. Board / die level
The S2 ("Sparrow 2") die is the same family we already drive on the goggles (`2ca3:1020`, BootROM
`2ca3:0040`, LK `18d1:d00d`), so `tools/safe-restore/rescue_die.py` is the recovery path — but the air
unit has no exposed console, no microSD boot, and (for the Pro) an eMMC we have never seen. The chip
markings are known from the FCC internal photos (§2); the flash vendor and the test pads are not — do not
plan an eMMC-level experiment before the pads are photographed.

## 4. First bench session (~30 min, read-only until step 3)

### 4.1 Enumerate
```sh
lsusb -v -d 2ca3:0020 | tee /tmp/airu_lsusb.txt   # bcdDevice, iConfiguration, IF4 ff/43/01 present?
dmesg | tail -40                                    # attach/rebind sings the same tune as the goggles?
```
Record `iSerial`, `bcdDevice` and whether interface 4 exists. A goggles in `acm,adb` also shows up as
`2ca3:0020`, so check the interface list, not the VID/PID.

Bench power first: USB-C does not power the unit. Feed it through the 3-in-1 cable — `9 V` (Air Unit,
range 3.7–13.2 V) or `17 V` (Pro, 7.4–26.4 V) — *then* plug USB-C into the host. Expect the device to
disappear when the DJI host software is not attached if it times out; keep a second `dmesg -w` running.

### 4.2 Identify
```sh
cd tools/duml
python3 exp_blackbox_rce.py --dst 0x1D --probe        # dry run: prints the frame, sends nothing
python3 exp_blackbox_rce.py --dst 0x1D --probe --send --yes
```
`0xe8` = handler alive (shell ran), `0x00` = injected command ran, `0xe0` = no handler at that address,
`0xd7` = exporter busy (clear with `--cancel` / `--stop`). If `0xe0`, relocate with `--scan`, then sweep
`--dst 0x00..0x3f` with `--probe` — the blackbox pack-id is 8-bit and per-build.

Identity (module name + version, needed to confirm `za530` vs `za5305`): read the air-side identity/upgrade
hosts `0x1F`/`0x48` with `00/01` and the `00/4F` XML chunks, exactly as `duml identify --xml` does for the
goggles' `0xBC`.

### 4.3 Root + shell
```sh
python3 exp_blackbox_rce.py --dst 0x1D --marker --send --yes
python3 exp_blackbox_rce.py --dst 0x1D --cmd "foo;id > /blackbox/system/odji_id.txt" --send --yes
```
Then the ADB composition switch on-device (goggles `boot-adb.sh` equivalent): kill any on-device `adb`
client first, `setprop service.adb.root 1`, `setprop sys.usb.config none`, then
`setprop sys.usb.config rndis,mass_storage,bulk,acm,adb`, and wait for `init.svc.adbd=running` +
`/dev/usb-ffs/adb/ep2`. The public O4 write-up needs exactly this dance because a running `adb` client
holds port 5037 and `adbd` aborts. Air-side RNDIS is `192.168.42.x` (not the goggles' `192.168.60.x`).

## 5. Payload: what the first rooted session must capture

1. `/proc/cmdline`, `/proc/version`, `getprop`, `mount`, `cat /proc/partitions` — boot state, verity,
   secure-debug and fuse flags; the air side has never been measured.
2. `/system/etc/dji.json` — the **air unit's own** route table (domains, roles, peer map). This is what
   turns "0x1D works" into a full service map, and it is the file that lets us re-derive host ids for any
   firmware revision.
3. `/data/upgrade/device_info.json` + the staging dirs — module list, package names, `antirollback`.
4. Partition dumps (read-only, `dd` → `/blackbox` or over netcat), starting with `boot`, `system`,
   `vendor`, `odm`, `blackbox`, and the `env`/`UNR0` KV.
5. Radio/PHY parameters: `pwr`/band tables and the TX power level map (25/50/100/200/400/700 mW here,
   1200 mW on the Pro, 0.5 dB steps, ±6 fine-tune). Highest-value item is the air-side `bw_code` table:
   the 60/80 MHz modes certify codes that the goggles' `l1c_bllk.bin` table does not contain (§1).
6. `/data/dji`, `/blackbox/*.log` — the air-side services' own logs (same trick as `g3-mb-route-map.md`).

## 6. Constraints and risks

- **`IM*H`/`UFIE` + RSA-3072 means no offline repack.** The unit is the only decryptor: plan on live
  extraction, not on patching a downloaded package.
- **Antirollback.** `0400` on the Lite is reported to flip `antirollback` to 1 (and the Pro's current
  `cfg.sig` already carries 2). Flashing an older package after that is refused, so never "test" a
  downgrade on the unit we care about.
- **Do not run the public `/dev/mem` SELinux-permissive flip.** It writes one byte at physical
  `0x011c5998` on the shared 5.4.123-rt59 kernel. Addresses differ per build (the G3's is elsewhere),
  and a wrong write on a unit with no console is a hard hang. Confirm the kernel base and the target
  symbol first, and prefer not needing it at all.
- **No recovery console.** Brick recovery = die BootROM rescue + Assistant 2. Photograph the board and
  find the pads before any flash-level experiment.
- **One frame at a time.** Log every TX/RX (`--log-dir`), keep the marker files, and never write outside
  `/blackbox` until the boot chain is understood.

## 7. Open questions

- Module name of *our* two units (`za530` vs `za5305` vs a `Wide` variant) — identity XML, §4.2.
- Does the Pro's blackbox sit at the same pack-id `0x1D`? Only the Lite is claimed publicly.
- Is `dji_blackbox` reachable **over the air link** (goggles → air), or only over USB? Surface B assumes
  the router forwards it; nobody has published that.
- Where does the air unit cache its own OTA package? (A pre-root extraction would remove the need to
  dump flash at all.)
- Is the `60 MHz` bandwidth of the O4 + Goggles 3 an air-side mode or a goggles-side demod setting? It is
  the natural first RF experiment once a shell exists.
- Which `bw_code` values back 60/80 MHz, and does the goggles' L1C accept them (the `CMD_SET_BW` surface
  already bit us at `bw=3`)?
- The O4 pair carries DJI's S2 die but is certified 5.1/5.8 G only, while the same die reaches 2.4 G and
  the DFS bands on DST-2. Is that a hard RF limit (PA/filter population) or a firmware band mask? The
  answer decides whether an air unit can ever be pointed at the goggles' 2.4 G / 5.5 G channels.
