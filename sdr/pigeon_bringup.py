#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Reversible LK bringup for the DJI Goggles 2 (`ZV900`) Pigeon die.

Resets the Pigeon radio die (`2ca3:5002`) via host `gpio0`, boots stock
`bootarea.img` into Little Kernel (`18d1:d00d`) via `die_probe brload`, and
loads the six `modem-*` staging partitions via `/system/bin/fastboot` while
deliberately **omitting `modem-pub_key`**.

Because `modem-pub_key` is omitted, Pigeon LK stays in verify mode 0 (flags
`0x214`, checksum-only, no RSA signature check) and boots a repacked plaintext
`normal.img` / `cp.img`.  Note: `modem-*` are LK staging partitions (not
strictly RAM-only), and no host `/system`, `/vendor`, bootloader, OTP, efuse,
or RPMB is ever touched.  Stock `dji_sdrs_agent` re-flashes all seven `modem-*`
from `/vendor` on every normal boot, so `--restore` (or power-cycle) returns
the unit 100% to stock.
"""

from __future__ import annotations

import argparse
import subprocess
import sys
import time
from pathlib import Path

BOOTAREA_PATH = "/vendor/modem_firmware/pigeon/bootarea.img"
DIE_PROBE_PATH = "/data/local/tmp/die_probe"
FASTBOOT_PATH = "/system/bin/fastboot"

# Exact volatile DDR-backed partition order from /system/etc/dji.json,
# intentionally omitting `modem-pub_key`.
VOLATILE_PARTITIONS: list[tuple[str, str]] = [
    ("modem-share_info", "/vendor/modem_firmware/pigeon/info.img"),
    ("modem-rta7_nvram", "/cali/sdr/nvram/rta7_nvram_r2.bin"),
    ("modem-rf_nvram", "/cali/sdr/nvram/rf_nvram.bin"),
    ("modem-amt", "/cali/sdr/nvram/amt.bin"),
    ("modem-package", "/vendor/modem_firmware/pigeon/cp.img"),
]

FORBIDDEN_PARTITIONS = frozenset({
    "modem-pub_key",
    "efuse",
    "bootloader",
    "bootloader2",
    "flyctrl",
    "flyctrl2",
    "m7fw",
    "m7fw2",
    "cmpu_kdr",
})


def adb_shell(cmd: str, serial: str | None = None, check: bool = True, timeout: int = 60) -> str:
    argv = ["adb"]
    if serial:
        argv += ["-s", serial]
    argv += ["shell", cmd]
    res = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=timeout)
    if check and res.returncode != 0:
        raise RuntimeError(f"adb shell failed ({res.returncode}): {cmd}\n{res.stdout}")
    return res.stdout.strip()


def adb_push(local: Path, remote: str, serial: str | None = None) -> None:
    argv = ["adb"]
    if serial:
        argv += ["-s", serial]
    argv += ["push", str(local), remote]
    res = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=120)
    if res.returncode != 0:
        raise RuntimeError(f"adb push failed: {res.stdout}")


def find_usb_devnode(vid: str, pid: str, serial: str | None = None) -> str | None:
    script = (
        f"for d in /sys/bus/usb/devices/*; do "
        f"[ -f \"$d/idVendor\" ] || continue; "
        f"v=$(cat \"$d/idVendor\" 2>/dev/null); "
        f"p=$(cat \"$d/idProduct\" 2>/dev/null); "
        f"if [ \"$v\" = \"{vid}\" ] && [ \"$p\" = \"{pid}\" ]; then "
        f"  b=$(cat \"$d/busnum\"); n=$(cat \"$d/devnum\"); "
        f"  printf '/dev/bus/usb/%03d/%03d\\n' \"$b\" \"$n\"; break; "
        f"fi; done"
    )
    out = adb_shell(script, serial=serial, check=False)
    for line in out.splitlines():
        line = line.strip()
        if line.startswith("/dev/bus/usb/"):
            return line
    return None


def wait_for_usb(vid: str, pid: str, timeout_s: float = 15.0, serial: str | None = None) -> str:
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        node = find_usb_devnode(vid, pid, serial=serial)
        if node:
            return node
        time.sleep(0.25)
    raise TimeoutError(f"timed out waiting for USB {vid}:{pid}")


def pulse_gpio0(serial: str | None = None) -> None:
    cmd = (
        "echo 0 > /sys/class/gpio/export 2>/dev/null || true; "
        "echo out > /sys/class/gpio/gpio0/direction; "
        "echo 0 > /sys/class/gpio/gpio0/value; "
        "sleep 1; "
        "echo 1 > /sys/class/gpio/gpio0/value"
    )
    adb_shell(cmd, serial=serial)


def cmd_restore(serial: str | None = None) -> int:
    print("[restore] starting dji.sdrs_agent_service=1 and pulsing gpio0...")
    adb_shell("setprop dji.sdrs_agent_service 1", serial=serial)
    time.sleep(0.5)
    pulse_gpio0(serial=serial)
    node = wait_for_usb("2ca3", "5002", timeout_s=25.0, serial=serial)
    print(f"[restore] OK: stock Pigeon back online at {node} (2ca3:5002)")
    return 0


def cmd_bringup(
    normal_img: Path,
    cp_img: Path | None = None,
    info_img: Path | None = None,
    serial: str | None = None,
    dry_run: bool = False,
    keepalive: bool = False,
) -> int:
    # Sanity-check target device is ZV900.
    dev = adb_shell("getprop ro.product.device", serial=serial)
    if dev != "e3t_zv900":
        raise RuntimeError(f"refusing to run: expected e3t_zv900, got {dev!r}")

    remote_normal = "/data/local/tmp/normal_volatile.img"
    remote_cp = "/data/local/tmp/cp_volatile.img" if cp_img else "/vendor/modem_firmware/pigeon/cp.img"
    remote_info = "/data/local/tmp/info_volatile.img" if info_img else "/vendor/modem_firmware/pigeon/info.img"

    plan = [
        ("modem-share_info", remote_info),
        ("modem-rta7_nvram", "/cali/sdr/nvram/rta7_nvram_r2.bin"),
        ("modem-rf_nvram", "/cali/sdr/nvram/rf_nvram.bin"),
        ("modem-amt", "/cali/sdr/nvram/amt.bin"),
        ("modem-package", remote_cp),
        ("modem-normal", remote_normal),
    ]
    for part, _ in plan:
        if part in FORBIDDEN_PARTITIONS:
            raise RuntimeError(f"SAFETY ABORT: forbidden partition {part!r}")

    print(f"[bringup] target={dev}  normal={normal_img} ({normal_img.stat().st_size} B)")
    if dry_run:
        print("[dry-run] would stop dji.sdrs_agent_service, pulse gpio0, brload bootarea.img, and flash:")
        for part, path in plan:
            print(f"  fastboot flash {part} {path}")
        return 0

    print(f"[1/5] pushing volatile images to /data/local/tmp/ ...")
    if info_img:
        adb_push(info_img, remote_info, serial=serial)
    if cp_img:
        adb_push(cp_img, remote_cp, serial=serial)
    adb_push(normal_img, remote_normal, serial=serial)

    print("[2/5] stopping dji_sdrs_agent and pulsing gpio0 -> BootROM (2ca3:0040) ...")
    adb_shell("setprop dji.sdrs_agent_service 0", serial=serial)
    time.sleep(0.5)
    pulse_gpio0(serial=serial)
    br_node = wait_for_usb("2ca3", "0040", timeout_s=10.0, serial=serial)
    print(f"      BootROM at {br_node}")

    print("[3/5] brload bootarea.img -> LK (18d1:d00d) ...")
    br_out = adb_shell(f"DIE_PROBE_ALLOW_SEND=1 {DIE_PROBE_PATH} {br_node} brload {BOOTAREA_PATH}", serial=serial)
    print("      " + br_out.replace("\n", "\n      "))
    lk_node = wait_for_usb("18d1", "d00d", timeout_s=10.0, serial=serial)
    print(f"      LK at {lk_node}")

    gv_out = adb_shell(f"DIE_PROBE_ALLOW_SEND=1 {DIE_PROBE_PATH} {lk_node} fbgetvar", serial=serial)
    print("      " + gv_out.replace("\n", "\n      "))

    print("[4/5] volatile fastboot load (6 DDR partitions, NO modem-pub_key) ...")
    for part, path in plan:
        print(f"      flash {part} <- {path}")
        # modem-normal jumps immediately to Linux; fastboot may return OKAY or disconnect on boot.
        is_normal = part == "modem-normal"
        out = adb_shell(f"{FASTBOOT_PATH} flash {part} {path}", serial=serial, check=not is_normal, timeout=60)
        if out:
            print("        " + out.replace("\n", "\n        "))

    print("[5/5] waiting for Pigeon Linux (2ca3:5002) ...")
    pigeon_node = wait_for_usb("2ca3", "5002", timeout_s=25.0, serial=serial)
    print(f"      Pigeon online at {pigeon_node}!")

    if keepalive:
        print("      re-enabling dji.sdrs_agent_service=1 for host keepalive (iface 6 ADB stays free) ...")
        adb_shell("setprop dji.sdrs_agent_service 1", serial=serial)
        time.sleep(2.0)

    # Inspect USB interfaces and check host `adb devices`.
    iface_info = adb_shell(
        "for p in /sys/bus/usb/devices/*; do "
        "  [ -f \"$p/idProduct\" ] && [ \"$(cat $p/idProduct 2>/dev/null)\" = \"5002\" ] || continue; "
        "  dev=$(basename \"$p\"); "
        "  for d in /sys/bus/usb/devices/${dev}:1.*; do "
        "    [ -f \"$d/bInterfaceClass\" ] || continue; "
        "    echo \"$(basename $d): $(cat $d/bInterfaceClass)/$(cat $d/bInterfaceSubClass)/$(cat $d/bInterfaceProtocol)\"; "
        "  done; "
        "done",
        serial=serial,
        check=False,
    )
    print("      USB interfaces:\n      " + iface_info.replace("\n", "\n      "))

    adb_list = adb_shell("/system/bin/adb devices -l 2>&1 || true", serial=serial, check=False)
    print("      host adb devices:\n      " + adb_list.replace("\n", "\n      "))
    return 0


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--normal", type=Path, help="path to repacked volatile plaintext normal.img")
    p.add_argument("--cp", type=Path, help="path to repacked volatile plaintext cp.img")
    p.add_argument("--info", type=Path, help="path to repacked volatile plaintext info.img")
    p.add_argument("--restore", action="store_true", help="restore 100% stock Pigeon via dji_sdrs_agent")
    p.add_argument("--dry-run", action="store_true", help="print plan without touching hardware")
    p.add_argument("--keepalive", action="store_true", help="re-enable dji.sdrs_agent_service=1 after boot to prevent 45s watchdog reset")
    p.add_argument("-s", "--serial", help="ADB serial of host Goggles 2")
    args = p.parse_args(argv)

    if args.restore:
        return cmd_restore(serial=args.serial)
    if not args.normal:
        p.error("--normal <path> is required unless --restore is set")
    return cmd_bringup(
        args.normal,
        cp_img=args.cp,
        info_img=args.info,
        serial=args.serial,
        dry_run=args.dry_run,
        keepalive=args.keepalive,
    )


if __name__ == "__main__":
    raise SystemExit(main())
