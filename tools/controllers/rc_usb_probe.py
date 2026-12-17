#!/usr/bin/env python3
"""USB-side probe for DJI controllers: RC 2, RC-N series and RC Motion 3.

What it does, in increasing depth:

  --list      enumerate every DJI USB device (VID 2ca3) with its descriptor tree,
              interfaces and endpoints.  Safe, no I/O on the device.
  --duml      talk DUML to the controller on its vendor interface: handshake,
              version, firmware version, activation, date/time.  Read-only
              commands only; nothing here enters upgrade mode.
  --listen    decode every DUML frame the controller sends for N seconds
              (heartbeats, and 06/AE stick-state broadcasts if the model has them)
  --raw       dump the vendor interface to a file with a timestamp per read,
              for offline analysis when the framing is unknown (Motion 3)
  --selftest  build and re-decode a DUML frame without any hardware

Needs pyusb:  python3 -m venv ~/venvs/dji-rc && ~/venvs/dji-rc/bin/pip install pyusb

Notes from public reverse-engineering (see docs/guides/rc-and-motion-usb.md):
  * RC 2 (rc331, QCS5430) enumerates as 2ca3:1021 with IF0 vendor bulk
    (subclass 0x43) carrying DUML, IF1 MTP, IF2 ADB that stays offline.
  * RM-series smart controllers enumerate as 2ca3:1023 and also carry DUML on
    the vendor bulk interface, which is how dji-rc-joystick reads sticks.
  * Command replies of 0x01 on 00/0x sections are the "not authorised" answer;
    the device still answers, which is what makes the interface usable.
"""
from __future__ import annotations

import argparse
import json
import pathlib
import sys
import time

# Reuse the repository's DUML framing rather than re-inventing it.
_HERE = pathlib.Path(__file__).resolve()
for _cand in (_HERE.parents[2] / "tools" / "duml",):
    if _cand.is_dir():
        sys.path.insert(0, str(_cand))
try:
    from duml.frame import Frame, decode_stream, encode  # noqa: E402
except Exception:  # pragma: no cover - keeps --list usable without the lib
    Frame = None  # type: ignore[assignment]
    encode = None  # type: ignore[assignment]
    decode_stream = None  # type: ignore[assignment]

VID_DJI = 0x2CA3
KNOWN = {
    0x1021: "RC 2 (rc331, QCS5430)",
    0x1023: "RM-series smart controller (APQ8053)",
    0x0020: "Goggles (stock composition)",
    0x1020: "Internal die / aircraft link",
}


def _usb():
    try:
        import usb.core
        import usb.util
    except ModuleNotFoundError:
        sys.exit("PyUSB is missing: python3 -m venv ~/venvs/dji-rc && ~/venvs/dji-rc/bin/pip install pyusb")
    return usb.core, usb.util


# ---------------------------------------------------------------- enumeration
def cmd_list(_args) -> int:
    core, util = _usb()
    devs = list(core.find(find_all=True, idVendor=VID_DJI))
    if not devs:
        print("No DJI devices found on USB (VID 2ca3).")
        return 1
    for d in devs:
        name = KNOWN.get(d.idProduct, "unknown")
        print(f"\n{d.idVendor:04x}:{d.idProduct:04x}  {name}")
        for attr in ("manufacturer", "product", "serial_number"):
            try:
                print(f"  {attr:14s} {getattr(d, attr)}")
            except Exception:
                pass
        try:
            print(f"  bcdUSB         {d.bcdUSB:#06x}  bcdDevice {d.bcdDevice:#06x}")
            print(f"  configs        {d.bNumConfigurations}")
        except Exception:
            pass
        for cfg in d:
            print(f"  config {cfg.bConfigurationValue}  {cfg.bNumInterfaces} interface")
            for intf in cfg:
                cls = f"{intf.bInterfaceClass:02x}/{intf.bInterfaceSubClass:02x}/{intf.bInterfaceProtocol:02x}"
                print(f"    IF{intf.bInterfaceNumber}  class {cls}  alt {intf.bAlternateSetting}")
                for ep in intf:
                    direction = "IN " if ep.bEndpointAddress & 0x80 else "OUT"
                    print(
                        f"      EP {ep.bEndpointAddress:#04x} {direction} "
                        f"{ep.bmAttributes & 0x03:#04x} maxpkt {ep.wMaxPacketSize}"
                    )
    return 0


def pick_interface(dev, want: int | None):
    """Return (interface_number, ep_out, ep_in) for the vendor bulk interface."""
    for cfg in dev:
        for intf in cfg:
            if want is not None and intf.bInterfaceNumber != want:
                continue
            if want is None and intf.bInterfaceClass not in (0xFF, 0x00):
                continue
            ep_out = ep_in = None
            for ep in intf:
                if (ep.bmAttributes & 0x03) != 0x02:
                    continue
                if ep.bEndpointAddress & 0x80:
                    ep_in = ep.bEndpointAddress
                else:
                    ep_out = ep.bEndpointAddress
            if ep_out and ep_in:
                return intf.bInterfaceNumber, ep_out, ep_in
    return None


def open_device(pid: int | None, iface: int | None, timeout_ms: int):
    core, util = _usb()
    kwargs = {"idVendor": VID_DJI}
    if pid:
        kwargs["idProduct"] = pid
    devs = list(core.find(find_all=True, **kwargs))
    if not devs:
        sys.exit("No device found")
    dev = devs[0]
    try:
        dev.set_configuration()
    except Exception:
        pass
    picked = pick_interface(dev, iface)
    if not picked:
        sys.exit("No vendor bulk interface found (try --iface N)")
    num, ep_out, ep_in = picked
    try:
        util.claim_interface(dev, num)
    except Exception as exc:
        sys.exit(f"Could not claim interface {num}: {exc}")
    dev.default_timeout = timeout_ms
    return dev, num, ep_out, ep_in


# ------------------------------------------------------------------- DUML I/O
SEQ = [0]


def send_frame(dev, ep_out: int, receiver: int, cs: int, ci: int, payload: bytes = b"") -> bytes:
    if encode is None:
        sys.exit("DUML library missing (tools/duml)")
    SEQ[0] = (SEQ[0] + 1) & 0xFFFF
    fr = Frame(sender=0x0A, receiver=receiver, seq=SEQ[0], cmd_type=0x40,
               cmd_set=cs, cmd_id=ci, payload=payload)
    raw = encode(fr)
    dev.write(ep_out, raw, 1000)
    print(f"  -> {raw.hex()}")
    return raw


def read_for(dev, ep_in: int, seconds: float, sink=None, quiet=False) -> list:
    """Read whatever arrives for ``seconds``; decode what decodes, dump the rest."""
    deadline = time.monotonic() + seconds
    buf = bytearray()
    frames = []
    while time.monotonic() < deadline:
        try:
            chunk = dev.read(ep_in, 4096, timeout_ms=250)
        except Exception:
            continue
        if not chunk:
            continue
        data = bytes(chunk)
        if sink is not None:
            sink.write(json.dumps({"t": time.time(), "len": len(data), "hex": data.hex()}) + "\n")
        buf += data
        if decode_stream is None:
            continue
        while buf:
            try:
                fr, used = decode_stream(buf)
            except Exception:
                break
            del buf[:used]
            frames.append(fr)
            if not quiet:
                print(f"  <- {fr}")
    if sink is not None:
        sink.flush()
    return frames


def cmd_duml(args) -> int:
    dev, num, ep_out, ep_in = open_device(args.pid, args.iface, args.timeout)
    print(f"Device {dev.idVendor:04x}:{dev.idProduct:04x} {KNOWN.get(dev.idProduct, '')} IF{num}")
    probes = [
        ("handshake", 0x00, 0x00, b""),
        ("get version", 0x00, 0x01, b""),
        ("get fw version", 0x00, 0x09, b""),
        ("activation", 0x00, 0x42, b""),
        ("date/time", 0x00, 0x0B, b""),
    ]
    for label, cs, ci, payload in probes:
        print(f"[{label}]")
        try:
            send_frame(dev, ep_out, args.target, cs, ci, payload)
        except Exception as exc:
            print(f"  Write failed: {exc}")
            continue
        frames = read_for(dev, ep_in, args.wait)
        if not frames:
            print("  (no response)")
        print()
    return 0


def cmd_listen(args) -> int:
    dev, num, ep_out, ep_in = open_device(args.pid, args.iface, args.timeout)
    print(f"Listening for {args.seconds:.0f}s on IF{num} ...")
    sink = open(args.out, "w", encoding="utf-8") if args.out else None
    try:
        frames = read_for(dev, ep_in, args.seconds, sink=sink)
    finally:
        if sink:
            sink.close()
    seen: dict[tuple[int, int], int] = {}
    for fr in frames:
        seen[(fr.cmd_set, fr.cmd_id)] = seen.get((fr.cmd_set, fr.cmd_id), 0) + 1
    print(f"\n{len(frames)} frames")
    for (cs, ci), n in sorted(seen.items(), key=lambda kv: -kv[1]):
        print(f"  {cs:02x}/{ci:02x}  x{n}")
    return 0


def cmd_raw(args) -> int:
    dev, num, ep_out, ep_in = open_device(args.pid, args.iface, args.timeout)
    out = pathlib.Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    print(f"Dumping IF{num} for {args.seconds:.0f}s to {out}")
    deadline = time.monotonic() + args.seconds
    total = 0
    with out.open("wb") as fh, out.with_suffix(".jsonl").open("w", encoding="utf-8") as meta:
        while time.monotonic() < deadline:
            try:
                chunk = dev.read(ep_in, 4096, timeout_ms=250)
            except Exception:
                continue
            if not chunk:
                continue
            data = bytes(chunk)
            fh.write(data)
            meta.write(json.dumps({"t": round(time.time(), 6), "len": len(data)}) + "\n")
            total += len(data)
    print(f"{total} bytes")
    return 0


def cmd_selftest(_args) -> int:
    if encode is None:
        print("DUML library missing")
        return 1
    fr = Frame(sender=0x0A, receiver=0x0D, seq=0x1234, cmd_type=0x40,
               cmd_set=0x00, cmd_id=0x01, payload=b"")
    raw = encode(fr)
    back = list(decode_stream(bytearray(raw)))[0]
    ok = back.cmd_set == fr.cmd_set and back.cmd_id == fr.cmd_id and back.seq == fr.seq
    print(f"{raw.hex()}  decode {'OK' if ok else 'MISMATCH'}")
    return 0 if ok else 1


def main(argv=None) -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--pid", type=lambda v: int(v, 0), default=None, help="USB PID (default: first 2ca3 device)")
    p.add_argument("--iface", type=int, default=None, help="interface number (default: first vendor interface)")
    p.add_argument("--target", type=lambda v: int(v, 0), default=0x0D, help="DUML recipient (0x0D = RC)")
    p.add_argument("--timeout", type=int, default=1000, help="USB timeout in ms")
    sub = p.add_subparsers(dest="cmd")
    sub.add_parser("list")
    d = sub.add_parser("duml"); d.add_argument("--wait", type=float, default=1.0, help="wait time per command")
    ls = sub.add_parser("listen"); ls.add_argument("seconds", type=float); ls.add_argument("--out")
    rw = sub.add_parser("raw"); rw.add_argument("seconds", type=float); rw.add_argument("--out", required=True)
    sub.add_parser("selftest")
    args = p.parse_args(argv)
    args.cmd = args.cmd or "list"
    return {"list": cmd_list, "duml": cmd_duml, "listen": cmd_listen,
            "raw": cmd_raw, "selftest": cmd_selftest}[args.cmd](args)


if __name__ == "__main__":
    sys.exit(main())
