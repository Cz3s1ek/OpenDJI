# USB OTG Hosting & Field Control (Orange Pi 5 → Goggles N3)

[Jump to mobile field hosts](#mobile-field-hosts)

**Status: ⚠️ host-side verified; the goggles link was observed once and is being
re-established.**

This page records how a small Linux host (Orange Pi 5, RK3588) can own the goggles over
USB, what each USB composition exposes, and the field controller built on top
([`tools/field/odji_field.py`](../../tools/field/odji_field.py)).

Tested on: Orange Pi 5, Linux `6.1.115-vendor-rk35xx` (aarch64), DietPi; Goggles N3
(`e3t_zv300`, product string `Goggles_N3 -8HAXMBF00136JX`, serial `987654321ABCDEF`).
The N3 enumerated once as `2ca3:0020` and disconnected; the role/VBUS findings below are
from that host.

---

## 1. The two USB ports are different controllers

| Controller | Debugfs | Role now | What it is |
|---|---|---|---|
| `fc000000.usb` | `/sys/kernel/debug/usb/fc000000.usb/mode` | `device` (default) | USB-C OTG, dwc3; also the xHCI host `xhci-hcd.11` (`usb7`/`usb8`) when forced to host |
| `fcd00000.usb` | `/sys/kernel/debug/usb/fcd00000.usb/mode` | `host` | the USB-A ports (`usb1`/`usb2`), VBUS always on |

The USB-C port is a **dual-role** port. By default the Type-C stack
(`fusb302-6-0022` + `tcpm-6-0022`, `port0`) picks the role from the CC lines. When the
partner presents as a source, the Pi becomes a device and the goggles never enumerate.

Force host mode with:

```sh
echo host > /sys/kernel/debug/usb/fc000000.usb/mode
```

After that `port0` reports `data_role=host`, `power_role=source`, and
`/sys/class/extcon/extcon0/state` shows `USB_VBUS_EN=1`. The catch: the TCPM was bypassed,
so the `vbus5v0_typec` regulator (GPIO `gpiochip3` line 16) can stay `disabled` and the
source capability reports `CURRENT_MAX=0`. The port then has data-role host but may not
power the goggles.

**Reliable field setup:** use a USB-A port with a C-to-A cable. VBUS is always on there and
there is no role negotiation to lose. Use the USB-C port only when you can also confirm
`vbus5v0_typec` is enabled (or the goggles are self-powered).

## 2. What the goggles expose

### Stock composition (no root): `2ca3:0020`

Observed on the Pi as `usb 7-1`, high speed, product `Goggles_N3 -8HAXMBF00136JX`:

| Interface | Driver | What it gives |
|---|---|---|
| RNDIS | `rndis_host` | a network interface (`enx42037fa50b88`, MAC `42:03:7f:a5:0b:88`) — an IP link to the goggles |
| Mass storage | `usb-storage` | `sda`: the SD card (recordings, logs) |
| Vendor bulk | — | DUML: identity, composition switch, the root-enable scan |

This is the interesting one for a no-root field controller: the RNDIS link and the DUML
bulk endpoint exist before any exploit.

### Rooted composition: `acm,adb`

`tools/root/adb_enable.py` re-enumerates the goggles as `MI_00` ACM (`class 2/2/1`) and
`MI_02` ADB (`ff/42/01`, EP `0x02/0x83`). This is what the daemon and the mods use.

### The radio die is a third device

After the volatile bring-up the Sparrow2 die appears as `2ca3:1020` (USB 3.0, 5000 Mbps)
with `usb0bulk10` for I/Q. That is independent of the ADB composition and is what
`s2_sdr_daemon` talks to.

## 3. What we have not measured yet

- The goggles' IP address on the RNDIS link (DHCP server vs static), and whether anything
  listens there (SSH, HTTP, DUML-over-TCP).
- Whether the mass-storage interface can be mounted read-write while the goggles run.
- Whether the DUML bulk endpoint can start the daemon or switch composition without ADB.
- Whether VBUS can be enabled reliably through the TCPM (not the debugfs bypass) so the
  USB-C port can host.

Each is a short experiment once the N3 enumerates again; the field controller is the tool
to run them from.

## 4. The field controller

`tools/field/odji_field.py` is a stdlib-only Python controller for the host the goggles are
plugged into (Orange Pi, laptop, Termux). It detects the goggles, enables ADB if needed,
runs the existing bring-up, and drives the existing `analog.cmd` / `analog.status`
contract. Nothing runs on the goggles beyond what the repository already deploys.

| Command | Effect |
|---|---|
| `detect` | USB (`2ca3:*`) and adb state as JSON |
| `up [--skip-bringup] [--no-root]` | root if needed, bring up, start the daemon |
| `down` | stop the daemon and restore stock |
| `status [--json]` | `analog.status` as key/value or JSON |
| `cmd "<line>"` | append one command to `analog.cmd` |
| `mode <band> <ch>` | tune an analog channel from the built-in plan |
| `mods <args>` | forward to `mods/host/odji_ctl.py` |
| `serve --host 0.0.0.0 --port 8080` | phone control page + JSON API |
| `install-service` | systemd unit for `serve` |

The HTTP API is four calls: `GET /api/status`, `GET /api/detect`, `POST /api/cmd`
(`{"line": "..."}`) and `POST /api/mode` (`{"band": "A", "ch": 4}`). The page is a
single dark HTML file with channel pickers and buttons for ANALOG / DIGITAL / SCAN /
CAPTURE / GATE-SCAN / antenna cycling, polling status every 2 s.

Deployment is a 1.2 MB bundle (the `sdr/` scripts and binaries, `tools/root/adb_enable.py`,
`mods/host/`, the manifest and the field script):

```sh
rsync -a bundle/ root@<host>:/opt/odji-field/
ssh root@<host> python3 /opt/odji-field/tools/field/odji_field.py detect
ssh root@<host> python3 /opt/odji-field/tools/field/odji_field.py install-service
```

The controller was verified on the Orange Pi: `detect` and `serve` work without the
goggles; `up` stops at `ensure_adb` until the N3 enumerates.

## Mobile field hosts

### Mobile OTG — Orange Pi 5 as the OpenDJI field host (2026-12-09)

Question: what can a portable Linux box do for OpenDJI "on the go"? Scope
here = the Orange Pi 5 (OP5, Rockchip RK3588S, Armbian/Debian, aarch64).

#### 0. Framing: AOA is the wrong protocol (host = host)

AOA (Android Open Accessory) is for the case where the *phone is the USB
device* and an external accessory talks to it. Here the OP5 is the **USB
host** and the goggles are the device — plain USB host semantics apply, and
since the OP5 runs real Linux, the host side is byte-for-byte the same
setup as the PC: `adb` client → goggles' adbd, plus our bash/python
scripts unchanged. AOA is not applicable at any layer.

#### 1. Composition facts (from firmware, host-verified)

- Stock composition restores to `2ca3:1020` (DIGITAL); our bringup deploys
  the same class. ADB+ACM persists across replug on G3 (fw 1400); only a
  real power-off re-needs `adb_enable.py` (07/60..65) on N3-armed dirs.
- `/dev/ttyGS0` (the ACM function) is a **duss ROUTE channel**:
  `sys_route_control_ttygs0_channel` (dji_sys, N3 decomp 47100) toggles it
  via `duss_event_control_rt_byname(..., "/dev/ttyGS0", on)`; the USB bulk
  slave path sits next to it (`sys_route_control_bulk_slave_channel`).
  This is the transport DJI Assistant 2 speaks — the same duss
  event/ps layer that carries `gui_user_status`.
- There is **no getty/duss_shell on ttyGS0** (0 hits) — the ACM is a
  binary ROUTE mux, not a console. A raw serial terminal sees framing
  bytes, not a shell prompt.

#### 2. Tier 1 — full Linux host: everything, zero porting

The OpenDJI runtime already runs **on the goggles**; the host needs only
adb + bash + python3:

- `sudo apt install adb git python3` + the `2ca3` udev rule
  (`SUBSYSTEM=="usb", ATTRS{idVendor}=="2ca3", MODE="0666"`).
- `tools/odji-mobile.sh` (this branch) wraps: preflight, full bringup
  (`start`), daemon-only (`resume`), status, keep-awake deploy, log tail,
  stop/stock-restore. Same env knobs as the PC (`ODJI_TARGET`, `ODJI_ANT`,
  `ODJI_ROUTE`, `ADB`).
- Mod booting = what `odji_analog_start.sh` already does (push mods +
  basename preload list + restart the UI service). Root acquisition =
  perma-root arming via adb shell (`sys_perf` hooks) — a field unit can be
  rooted from the Pi; an armed unit boots with adb-root by itself.
- adb auth: goggles' adbd may pop its RSA prompt **on the goggles'
  screen** (accept with the goggles' buttons) — or none if
  `ro.adb.secure=0`. Test on first connect.
- USB plug into the OP5's **USB 3.0 Type-A** port (the Type-C is
  OTG/device-oriented): full USB3 for IQ pulls.

#### 3. The RK3588S bonus — a portable realtime decode rig (gap 3)

The OP5 is not just a terminal: 4× Cortex-A76 + NEON. The host reference
decoder hits `242 fps @ 25.02 dB` PSNR on x86; the on-device G3 scalar
loop is ~8× realtime-slow (`~160 ms` CPU/field vs the 20 ms PAL field).
An A76 is roughly a few× below the x86 host per core, but with the NEON
phase pipeline (L1P FIR trick: video-LPF alpha 0.693 → 4-tap FIR <1% err;
sync-LPF alpha 0.168 → decimated) the ffmpeg-free scalar+NEON decoder
plausibly lands at or above 50 fields/s **on the Pi**. That turns the
rig into: goggles + OP5 + battery bank = standalone analog receiver with
capture-to-disk — no laptop. Cross-compile target for `build.sh`
(aarch64) already exists; only the decoder binary needs to run host-side
(its IQ source = the goggles' USB3 gadget, or a disk pull).

Open item: measure the scalar+NEON demod on the Pi (bench_demod) before
promising realtime — the 8× gap is against the G3, not the x86 host.

#### 4. Tier 2 — wireless: adb over the goggles' WiFi

`dji_network` runs on the goggles. With root: `setprop
service.adb.tcp.port 5555 && stop adbd && start adbd` → any host
(including the OP5 over wlan) does `adb connect <ip>:5555`. Cable-less
control in the field. Untested. Caveat: WiFi and the SDR RX share the
5 GHz band — streaming over the hotspot while receiving may hit the
same WiFi-bleed trap documented in rxdfe-and-iq-streaming.md.

#### 5. Tier 3 — future: speak duss ROUTE directly

A host-side binary (or app on an unrooted Android) could claim the
goggles' bulk/ACM interfaces and speak the **duss ROUTE** framing — the
layer DJI Assistant 2 uses. Open items: ROUTE message framing (header,
channel ids, checksum — from `sys_route_control_*` + the duss transport
lib, needs a full G3 lib64 pull + decomp), which channels are usable
externally, and whether the layer authenticates. Heavy; only worth it if
adb is unavailable.

#### 6. Power notes (OP5 as host)

- The goggles run from their own battery; USB is data (+ slow charge at
  best). The OP5 needs its own PSU in the lab; in the field a PD
  powerbank (9 V PD → 5 V) feeds it.
- With `keep_awake.sh` armed (marker + otg_state hold) the link survives
  idle; the inactivity beep may still sound, but no suspend and no auto
  power-off.

#### 7. OP5 checklist (paste back outputs)

```
sudo apt install adb git python3
# udev rule per above, then:
adb devices                       # expect 2ca3 gadget / goggles serial
adb shell getprop ro.product.device   # e3t_zv902 (G3) / e3t_zv300 (N3)
adb root && adb shell id              # uid=0?
tools/odji-mobile.sh init
tools/odji-mobile.sh start            # full bringup, ODJI_ANT=ant3 default
tools/odji-mobile.sh keepawake
sdr/bench.sh                          # optional: decode baseline on the Pi
```

Open risks: RK3588S USB3 host + the goggles' ffs.adb function (worked
from the x86 Linux host — same kernel driver family on the Pi); power
brownout during bringup if the Pi is powerbank-fed (use a 5 V/3 A+ bank).

#### 8. Shipped: the WebUSB field client (2026-12-09)

Built + deployed on the OP5 as a systemd service (`opendji-web.service`,
port 8443): static web app, in-page ADB over WebUSB
(`@yume-chan/adb` + `@yume-chan/adb-daemon-webusb`, bundled by esbuild into
one 141 KB `bundle.js`). Source: `tools/opendji-web/` (build.sh + server.py
with self-signed TLS for the secure-context requirement).

Phone steps: open `https://192.168.50.58:8443` (LAN) or the tailnet IP,
accept the cert warning, Connect, pick the goggles in Chrome's USB picker,
accept the USB-debugging prompt on the goggles' screen if it appears.
Then: daemon start/stop (ANT + route selects), tune (`B8 5866`), 47ch scan,
keep-awake (arms the shutdown marker + otg_state hold), log tails, free
shell — the full on-the-go control plane without any install.

Verified so far: build, TLS serving (200 on all interfaces), bundle
integrity (ADB packet constants present). NOT yet verified: the real
auth handshake against live goggles (no unit on the bus at build time)
— first phone session should confirm step 2-3 above.
