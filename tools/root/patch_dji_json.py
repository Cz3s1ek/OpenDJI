#!/usr/bin/env python3
"""patch_dji_json.py — add the four sections duss_shell needs on N3.

The stock N3 /system/etc/dji.json has the full MB route table but lacks the
rmlsync `mb_channel`, `host_id_maptable`, `usbaoa_devs_array`, and
`process.duss_shell.self_lib` keys.  duss_shell's event client fails with
"Can't get mb_channel" / -1001 without them.  This script takes a copy of the
stock JSON (e.g. pulled with `adb pull /system/etc/dji.json`) and writes a
patched copy suitable for /data/local/tmp/dji.json (the flock_redirect shim
rewrites /system/etc/dji.json to that path).

Schema derived in findings/protocol/g3-mb-route-map.md (lines 102-136):
  mb_channel.rml_sync_channel[] = {name, channel, attr.rml_sync:{host_id str,
      enable_topo_sync number, edge_trigger number}}
  mb_channel.channel_list[]     = {name, channel, attr}
  host_id_maptable.target_map   = []
  usbaoa_devs_array             = []          (TOP-LEVEL, not router_control)
  process.duss_shell            = {log:{default_level:"debug"}, self_lib:[]}

Usage:
  python3 tools/root/patch_dji_json.py /path/to/dji.json /path/to/patched.json
  python3 tools/root/patch_dji_json.py --selftest
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

HOST_ID = "0x1c01"  # dji_sys / glass system_service


def patch(d: dict) -> dict:
    d.setdefault("mb_channel", {
        "rml_sync_channel": [
            {
                "name": "rml_local",
                "channel": "local",
                "attr": {
                    "rml_sync": {
                        "host_id": HOST_ID,
                        "enable_topo_sync": 0,
                        "edge_trigger": 0,
                    }
                },
            }
        ],
        "channel_list": [
            {"name": "local", "channel": "local", "attr": {}}
        ],
    })
    d.setdefault("host_id_maptable", {"target_map": []})
    d.setdefault("usbaoa_devs_array", [])
    proc = d.setdefault("process", {})
    shell = proc.setdefault("duss_shell", {})
    shell.setdefault("log", {"default_level": "debug"})
    shell.setdefault("self_lib", [])
    return d


def selftest() -> int:
    base = {"process": {"dji_sys": {"log": {}}}}
    out = patch(dict(base))
    assert out["mb_channel"]["rml_sync_channel"][0]["attr"]["rml_sync"][
        "host_id"] == HOST_ID
    assert isinstance(out["mb_channel"]["rml_sync_channel"][0]["attr"][
        "rml_sync"]["enable_topo_sync"], int)
    assert out["host_id_maptable"] == {"target_map": []}
    assert out["usbaoa_devs_array"] == []
    assert out["process"]["duss_shell"]["self_lib"] == []
    # idempotent
    again = patch(out)
    assert again["mb_channel"] == out["mb_channel"]
    assert again["process"]["duss_shell"] == out["process"]["duss_shell"]
    print("selftest: OK")
    return 0


def main() -> int:
    if len(sys.argv) == 2 and sys.argv[1] == "--selftest":
        return selftest()
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    src, dst = Path(sys.argv[1]), Path(sys.argv[2])
    d = json.loads(src.read_text())
    patch(d)
    dst.write_text(json.dumps(d, indent=1))
    # validate round-trip
    json.loads(dst.read_text())
    print(f"patched {src} -> {dst} ({dst.stat().st_size} B)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
