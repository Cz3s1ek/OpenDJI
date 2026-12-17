#!/usr/bin/env python3
"""Capture and inspect the goggles' receive path while an RC link is live.

This is the read-only half of the SDR work: it drives the `die_probe` tunnel the
hook already exposes (`odji:iq` / `odji:rd`), pulls the buffer and runs
`sdr/rc_link_analyze.py` on it.  It never flashes a partition, never reboots the
die and never writes to /system — if no hook session is up, it says so.

    --plan        band-1 (2.4 GHz) channel arithmetic, no device needed
    --snapshot    read the RF/RXDFE registers that are currently programmed
    --run         capture N bytes into a file and analyse them

The frequency is *requested*, not applied: the register that selects the band
and NF code on RXDFE has not been verified, so a capture is always labelled
with both the requested frequency and the NF code that would be needed.
"""
from __future__ import annotations

import argparse
import json
import pathlib
import subprocess
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent

# Band 1 of the L1C band table: NF 1001..1200 -> 2400.5..2599.5 MHz, 1 MHz steps.
BAND1_FIRST_NF = 1001
BAND1_FIRST_MHZ = 2400.5
BAND1_LAST_MHZ = 2599.5


def nf_for(freq_mhz: float) -> int:
    if not (BAND1_FIRST_MHZ <= freq_mhz <= BAND1_LAST_MHZ):
        raise SystemExit(f"{freq_mhz} MHz is outside band 1 ({BAND1_FIRST_MHZ}-{BAND1_LAST_MHZ})")
    return BAND1_FIRST_NF + int(round(freq_mhz - BAND1_FIRST_MHZ))


def adb(*args: str, timeout: float = 30.0) -> str:
    p = subprocess.run(["adb", *args], capture_output=True, text=True, timeout=timeout)
    return (p.stdout or "") + (p.stderr or "")


def serial() -> str | None:
    out = adb("devices")
    for line in out.splitlines()[1:]:
        parts = line.split()
        if len(parts) >= 2 and parts[1] == "device":
            return parts[0]
    return None


def shell(cmd: str, timeout: float = 40.0) -> str:
    return adb("shell", cmd, timeout=timeout)


def cmd_plan(args) -> int:
    nf = nf_for(args.freq)
    print(json.dumps({
        "requested_mhz": args.freq,
        "band": 1,
        "nf_code": nf,
        "band_span_mhz": [BAND1_FIRST_MHZ, BAND1_LAST_MHZ],
        "step_mhz": 1.0,
        "note": "NF is the channel number in the band table. The RXDFE band/NF selection register "
                "remains unverified, so --run measures the current setting.",
    }, indent=2))
    return 0


def cmd_snapshot(_args) -> int:
    s = serial()
    if not s:
        print("No ADB device found")
        return 1
    node = shell("ls /data/local/tmp/die_probe 2>/dev/null").strip()
    if "die_probe" not in node:
        print("No die_probe on the device. The hook session is inactive.")
        return 1
    regs = {"DFE_0c": "5002000c", "DFE_10": "50020010", "DFE_24": "50020024",
            "RXDFE_CH0_50": "52081050", "RF_AFE_A010": "5211a010"}
    out = {}
    for name, reg in regs.items():
        raw = shell(f"DIE_PROBE_ALLOW_SEND=1 /data/local/tmp/die_probe {name} fbraw 'odji:r32 {reg}'")
        out[name] = raw.strip().splitlines()[-1] if raw.strip() else ""
    print(json.dumps(out, indent=2))
    return 0


def cmd_run(args) -> int:
    s = serial()
    if not s:
        print("No ADB device found")
        return 1
    if "die_probe" not in shell("ls /data/local/tmp/die_probe 2>/dev/null"):
        print("No die_probe on the device. The hook session is inactive.")
        return 1
    nf = nf_for(args.freq)
    length = int(args.bytes)
    cfg = args.cfg
    dst = pathlib.Path(args.out)
    dst.parent.mkdir(parents=True, exist_ok=True)
    dev_f = f"/data/local/tmp/odji_{dst.stem}.bin"
    print(f"Requesting {args.freq} MHz (NF {nf}), {length} bytes, cfg {cfg}")
    t0 = time.monotonic()
    out = shell(f"rm -f {dev_f}; DIE_PROBE_ALLOW_SEND=1 /data/local/tmp/die_probe med fbraw 'odji:iq 50020000 731d8000 {length:08x} {cfg}'")
    print("  iq:", out.strip().splitlines()[-1] if out.strip() else "(empty)")
    grab = shell(f"rm -f {dev_f}; DIE_PROBE_ALLOW_SEND=1 /data/local/tmp/die_probe med fbraw 'odji:rd 731d8000 {length:08x}' {dev_f}")
    print("  rd:", grab.strip().splitlines()[-1] if grab.strip() else "(empty)")
    adb("pull", dev_f, str(dst))
    dt = time.monotonic() - t0
    size = dst.stat().st_size if dst.exists() else 0
    meta = {
        "requested_mhz": args.freq, "nf_code": nf,
        "bytes": size, "cfg": cfg, "elapsed_s": round(dt, 3),
        "applied": False,
        "note": "capture of the currently programmed tuning; frequency not switched",
    }
    dst.with_suffix(".json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")
    print(f"  {size} bytes -> {dst} ({dt:.2f}s)")
    if size and not args.no_analyse:
        subprocess.run([sys.executable, str(HERE / "rc_link_analyze.py"), str(dst),
                        "--fs", str(args.fs)], check=False)
    return 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--freq", type=float, default=2440.0, help="MHz (band 1, 2400.5-2599.5)")
    ap.add_argument("--fs", type=float, default=30.72, help="MSPS per antenna for analysis")
    sub = ap.add_subparsers(dest="cmd")
    sub.add_parser("plan")
    sub.add_parser("snapshot")
    r = sub.add_parser("run")
    r.add_argument("--bytes", type=lambda v: int(v, 0), default=0x100000)
    r.add_argument("--cfg", default="0x00103100")
    r.add_argument("--out", default="artifacts/rc-link/capture.iq")
    r.add_argument("--no-analyse", action="store_true")
    args = ap.parse_args(argv)
    args.cmd = args.cmd or "plan"
    return {"plan": cmd_plan, "snapshot": cmd_snapshot, "run": cmd_run}[args.cmd](args)


if __name__ == "__main__":
    raise SystemExit(main())
