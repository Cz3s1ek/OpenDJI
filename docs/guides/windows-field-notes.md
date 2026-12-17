# Windows field notes (goggles + controllers on a work laptop)

What actually works on a Windows box with no admin rights and no Linux, in
order of how little it disturbs the device.

## 1. ADB only — no driver surgery

Install platform-tools, put `adb.exe` on PATH, plug the goggles in and let
Windows install its own driver. `adb devices` works over the composite
interface the goggles already expose; nothing has to be re-bound.

```bat
adb devices
adb shell getprop ro.product.model
adb shell ls /data/local/tmp
adb pull /data/local/tmp/odji/bm.log .
```

Anything that is pure `adb shell` / `adb pull` runs unchanged from Linux —
including `tools/sdcard_probe.sh`, the log pulls and the register reads, as long
as the on-device side is already set up. `sdr/rc_link_capture.py` also works
because it only drives adb, but it needs a `die_probe` session that is already
running on the goggles.

### N3: ADB is not the same thing as the blackbox shell

On the N3 the root step (`exp_blackbox_rce.py`) gives you a **root shell**, not
an ADB device. ADB appears only when the USB composition includes `acm,adb`;
the stock composition (`rndis,mass_storage,bulk`) has no ADB interface, so
Windows shows only the vendor bulk interfaces and `adb devices` stays empty.

- Root shell: `py .\tools\duml\exp_blackbox_rce.py --shell --send --yes`. This
  is the blackbox/telnet shell, not adb.
- ADB: from that root shell run `sh /data/dji/boot-adb.sh` (N3 `0900`), or run
  `python .\tools\root\adb_enable.py --send --yes` on the G3. That switches the
  composition to `rndis,mass_storage,bulk,acm,adb`; only then does an ADB
  interface exist for `adb.exe`.
- If `adb devices` is still empty, the ADB interface has no driver: bind
  `MI_02` (class `ff/42/01`) to WinUSB with Zadig, or install the Google USB
  driver, then replug. The libusb binding the pyusb tools use is not the same
  thing and does not make the device visible to `adb.exe`.
- `adb tcpip 5555` is a dead end on N3 `0900`: `adbd` only listens on
  `127.0.0.1:5037`, the command drops the device off USB, and no listener ever
  opens on 5555 (`/proc/net/tcp` has no `0x15B3`). Use USB.
- Session root does not survive a replug or a power cycle; rerun the root step
  before expecting `adb shell id` to return `uid=0(root)`.

## 2. USB capture — the part Windows is actually better at

`USBPcap` + Wireshark records every control, bulk and interrupt transfer. That
is the cheapest way to see what DJI Assistant 2 does to an RC 2, because it
needs no re-binding and sees both directions.

- Install USBPcap, then Wireshark with the USBPcap interface.
- Filter on `usb.idVendor == 0x2ca3`.
- Start the capture, open DJI Assistant, let it identify the controller, then
  export the pcapng.
- Frames are DUML when the payload starts with `55`; `dji-dumlv1-proto.lua`
  (from `gregszero/dji-rc-joystick`) dissects them in Wireshark.

This gives the command set DJI's own tool uses — the same thing the public RC 2
notes reverse-engineered by hand.

## 3. pyusb tools — possible, but it costs you the normal driver

`tools/controllers/rc_usb_probe.py` needs libusb:

```bat
py -m venv %USERPROFILE%\venvs\dji-rc
%USERPROFILE%\venvs\dji-rc\Scripts\pip install pyusb libusb-package
%USERPROFILE%\venvs\dji-rc\Scripts\python tools\controllers\rc_usb_probe.py list
```

`libusb-package` ships the DLL, so no separate libusb install is needed.
`list` reads descriptors through the Windows driver stack and usually works
without any binding. `duml`, `listen` and `raw` need the vendor interface
bound to WinUSB first — via Zadig, **per interface**, not per device: binding
the whole composite device kills MTP and ADB until the driver is rolled back
(Device Manager → uninstall device → rescan).

On a work laptop, prefer section 2 over section 3: no driver changes, and the
capture is richer than what the probe would print.

## 4. What is worth collecting in 20 minutes

1. `adb shell getprop | findstr usb` on the goggles — the composition in use.
2. `adb shell ls -l /dev/ttyACM* /dev/ttyUSB*` — whether CDC-ACM enumerates at
   all, which is the open question for an external ELRS module.
3. A USBPcap of DJI Assistant talking to the RC 2, saved as `.pcapng`.
4. `rc_usb_probe.py list` output for the Motion 3, whatever ID it shows up as.

All four are read-only on the device and can be carried back on a USB stick.
