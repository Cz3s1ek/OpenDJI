# Termux field kit — manage N3 mods from a phone with odji-mods

> Use an Android phone with [Termux](https://termux.dev) from F-Droid, a
> USB-C OTG connection and N3 goggles. This guide assumes the F-Droid build
> rather than the Play Store build. No computer is needed in the field.
>
> **UNVERIFIED as of 2026-12-06.** Nobody has tested this workflow with a
> phone and N3 goggles yet. [README-manager.md](README-manager.md) covers
> known behavior. Each item marked **UNVERIFIED** needs hardware testing
> before it can become a confirmed procedure.

## One-time setup at home

Paste this block into Termux to install the tools and clone the repository.
It makes no changes to the goggles.

```bash
pkg update -y && pkg install -y python git android-tools
git clone <repo-url> ~/OpenDJI
cd ~/OpenDJI
```

As elsewhere in the repository, Git excludes compiled `.so` files.
Choose one of the following options.

- **A (recommended)** — Run `make docker` in `mods/` on a computer and copy
  `mods/build/` to the phone. For example, use `adb push` to transfer it to
  `/sdcard/Download/odji-build`, then use `termux-setup-storage` and `cp`.
- **B** — Run `odji_ctl.py install` from the computer over USB. You only
  need the phone for `apply`, `start` and `logs`.

All read-only commands work without `mods/build/`. By design, `install --apply`
refuses to proceed without it.

## Start each field session

```bash
cd ~/OpenDJI

# 1. Connect the cable and approve the USB permission prompt on the phone.
adb devices                       # exactly one entry in state "device"
adb shell id                      # must show uid=0(root)

# 2. Run read-only checks. The list command also works without goggles.
python3 mods/host/odji_ctl.py doctor
python3 mods/host/odji_ctl.py list
python3 mods/host/odji_ctl.py apply --dry-run

# 3. Write only what you need. Without --apply, changes are dry runs.
python3 mods/host/odji_ctl.py apply --apply
python3 mods/host/odji_ctl.py status
python3 mods/host/odji_ctl.py start --apply
python3 mods/host/odji_ctl.py logs --lines 40
```

`apply --apply` writes only under `/data/local/tmp/odji`. For writes to
`/vendor`, `install --apply` uses the existing two-domain procedure in
`tools/vendor_push.py`. The `su` domain handles the remount and verification,
and `dji_services` performs the write. This remains **UNVERIFIED in Termux**.
See the bench checklist below.

Use the kill switch to return to stock behavior.

```bash
python3 mods/host/odji_ctl.py stop --apply
```

## Persistence across reboots

Only proceed after a successful session.

```bash
python3 mods/host/odji_ctl.py install-persist --apply
# Read the block printed by the command, then power-cycle the goggles
# with the power button. On N3, adb reboot fails from su.
adb shell cat /data/local/tmp/odji/agent.log

# Remove the same block.
python3 mods/host/odji_ctl.py uninstall-persist --apply
```

`install-persist` adds a delimited line to `/data/dji/boot-adb.sh`, backs up
the script to `boot-adb.sh.odji-manager-bak` and checks syntax with `sh -n`.
To disable persistence without uninstalling it, use
`touch /data/local/tmp/odji/persist-off`. Remove that file with `rm` to
re-enable it. See the [exact boot hook](README-manager.md#boot-hook-exactly-what-install-persist-writes).

## Termux bench checklist — all items UNVERIFIED

| # | Claim | How to verify |
|---|---|---|
| 1 | Termux ADB reaches the goggles over OTG without an extra libusb installation | `adb devices` shows one entry in state `device` |
| 2 | Termux can read `/data/local/tmp/odji` and run `apply --apply` | `status` shows the expected intent and markers |
| 3 | The two-domain transfer of a `.so` works from the phone via root ADB | Check `install <id> --apply` and `md5sum` |
| 4 | The UI renders when the session starts from the phone's ADB domain | Check `frames` and the display. If rendering fails, use `stop --apply` |
| 5 | The boot hook survives a full power cycle | Check `agent.log` and `status` after restart |
| 6 | The OTG port supplies power (N3 lacks battery sysfs entries) | Check with a USB power meter. Otherwise the N3 runs on battery |

Record the method, device, firmware and date for each negative result.
Limit conclusions to the tested conditions (AGENTS.md §1.2).

## Limits

Use only your own hardware for receive-only work. Do not write to `/system`,
flash firmware or access block devices. The `DISABLED` kill switch and crash
guard still apply on the phone. This kit wraps the desktop commands and
uses the same write paths.
