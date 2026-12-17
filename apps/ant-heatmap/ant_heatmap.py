#!/usr/bin/env python3
"""ant_heatmap.py — live antenna heatmap for the ODJI Sparrow2 SDR.

Reads the daemon's ``analog.status`` and ``ant-survey.csv`` and renders a
compact terminal view of every RXDFE chain and every capturable two-chain pair.
It works on N3 (2 chains) and G3 (4 chains), with or without a live device.

The app never touches USB, the hook or RXDFE registers.  It is a pure consumer
of the ``odji-sensor-v1`` files documented in ``docs/reference/odji-sensor-api.md``.

Examples
--------
    # live from the goggles over adb
    ./ant_heatmap.py

    # one snapshot, no colour
    ./ant_heatmap.py --once --no-color

    # machine-readable snapshot
    ./ant_heatmap.py --once --json

    # replay saved files (tests, offline analysis)
    ./ant_heatmap.py --status-file status.txt --survey-file survey.csv --once

MIT, original code.  Own hardware only.
"""
from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
import time
from pathlib import Path
from typing import Iterable

ODJI_DIR = "/data/local/tmp/odji"
STATUS_PATH = f"{ODJI_DIR}/analog.status"
SURVEY_PATH = f"{ODJI_DIR}/ant-survey.csv"

# (mask, label, availability note)
CHAINS: tuple[tuple[int, str, str], ...] = (
    (0x01, "RX0", "G3"),
    (0x02, "RX1", "G3"),
    (0x04, "ANT2", "N3/G3"),
    (0x08, "ANT3", "N3/G3"),
)

# (mask, pair label, chain names)
PAIRS: tuple[tuple[int, str, str], ...] = (
    (0x03, "01", "RX0+RX1"),
    (0x05, "02", "RX0+ANT2"),
    (0x06, "12", "RX1+ANT2"),
    (0x09, "03", "RX0+ANT3"),
    (0x0A, "13", "RX1+ANT3"),
    (0x0C, "23", "ANT2+ANT3"),
)

# ---------------------------------------------------------------------------
# Parsing
# ---------------------------------------------------------------------------
def parse_status(text: str) -> dict[str, str]:
    """Parse ``analog.status`` key=value lines.  Unknown keys are preserved."""
    out: dict[str, str] = {}
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        out[key.strip()] = value.strip()
    return out


def parse_ant_scan(value: str) -> dict[int, int]:
    """Parse ``0x0004:640;0x0008:567`` into ``{0x04: 640, 0x08: 567}``."""
    out: dict[int, int] = {}
    for part in value.split(";"):
        part = part.strip()
        if ":" not in part:
            continue
        mask_s, rms_s = part.split(":", 1)
        try:
            out[int(mask_s, 16)] = int(rms_s)
        except ValueError:
            continue
    return out


def parse_survey_csv(text: str) -> tuple[str | None, list[dict]]:
    """Parse ``ant-survey.csv``.  Returns (target, rows)."""
    target: str | None = None
    rows: list[dict] = []
    for line in text.splitlines():
        line = line.strip()
        if not line:
            continue
        if line.startswith("#"):
            m = re.search(r"target=(n3|g3)", line, re.IGNORECASE)
            if m:
                target = m.group(1).lower()
            continue
        if line.lower().startswith("mask,"):
            continue
        parts = [p.strip() for p in line.split(",")]
        if len(parts) < 6:
            continue
        try:
            rows.append({
                "mask": int(parts[0], 16),
                "kind": parts[1].lower(),
                "rms0": int(parts[2]),
                "rms1": int(parts[3]),
                "corr": int(parts[4]),
                "sign": int(parts[5]),
            })
        except ValueError:
            continue
    return target, rows


def infer_target(status: dict[str, str], target: str | None,
                 rows: Iterable[dict]) -> str:
    """Infer N3 vs G3 from the survey header, masks or the AUTO scan."""
    if target in ("n3", "g3"):
        return target
    if any(int(r["mask"]) & 0x03 for r in rows):
        return "g3"
    if any(mask & 0x03 for mask in parse_ant_scan(status.get("ant_scan", ""))):
        return "g3"
    return "n3"


# ---------------------------------------------------------------------------
# Model
# ---------------------------------------------------------------------------
def chain_rows(status: dict[str, str], rows: list[dict], target: str) -> list[dict]:
    scan = parse_ant_scan(status.get("ant_scan", ""))
    survey_single = {r["mask"]: r["rms0"] for r in rows if r["kind"] == "single"}
    out = []
    for mask, label, note in CHAINS:
        available = target == "g3" or mask in (0x04, 0x08)
        rms = survey_single.get(mask, scan.get(mask, 0))
        out.append({
            "mask": mask,
            "mask_hex": f"0x{mask:04x}",
            "label": label,
            "note": note,
            "available": available,
            "rms": rms,
        })
    return out


def pair_rows(rows: list[dict], target: str) -> list[dict]:
    by_mask = {r["mask"]: r for r in rows if r["kind"] == "pair"}
    out = []
    for mask, label, names in PAIRS:
        if target != "g3" and mask != 0x0C:
            continue
        row = by_mask.get(mask)
        if row is None:
            out.append({
                "mask": mask,
                "mask_hex": f"0x{mask:04x}",
                "pair": label,
                "chains": names,
                "missing": True,
                "rms0": 0,
                "rms1": 0,
                "corr": 0,
                "sign": 0,
                "verdict": "no data",
            })
            continue
        item = {
            "mask": mask,
            "mask_hex": f"0x{mask:04x}",
            "pair": label,
            "chains": names,
            "missing": False,
            "rms0": row["rms0"],
            "rms1": row["rms1"],
            "corr": row["corr"],
            "sign": row["sign"],
        }
        item["verdict"] = pair_verdict(item)
        out.append(item)
    return out


def pair_verdict(pair: dict) -> str:
    if pair.get("missing"):
        return "no data"
    rmax = max(pair["rms0"], pair["rms1"])
    corr = pair["corr"]
    if rmax < 100:
        return "noise"
    if corr >= 700:
        return "coherent, strong" if rmax >= 500 else "coherent"
    if corr <= -700:
        return "anti-phase"
    if rmax >= 500:
        return "partial, strong"
    return "partial"


def best_chain(chains: list[dict]) -> dict | None:
    usable = [c for c in chains if c["available"] and c["rms"] > 0]
    return max(usable, key=lambda c: c["rms"]) if usable else None


def best_pair(pairs: list[dict]) -> dict | None:
    usable = [p for p in pairs if not p.get("missing")]
    return max(usable, key=lambda p: max(p["rms0"], p["rms1"])) if usable else None


def build_report(status_text: str, survey_text: str) -> dict:
    status = parse_status(status_text)
    target, rows = parse_survey_csv(survey_text)
    target = infer_target(status, target, rows)
    chains = chain_rows(status, rows, target)
    pairs = pair_rows(rows, target)
    return {
        "target": target,
        "status": status,
        "chains": chains,
        "pairs": pairs,
        "best_chain": best_chain(chains),
        "best_pair": best_pair(pairs),
    }


# ---------------------------------------------------------------------------
# Rendering
# ---------------------------------------------------------------------------
class Palette:
    def __init__(self, enabled: bool):
        self.enabled = enabled
        self.reset = "\x1b[0m" if enabled else ""
        self.dim = "\x1b[90m" if enabled else ""
        self.bold = "\x1b[1m" if enabled else ""
        self.cyan = "\x1b[36m" if enabled else ""
        self.green = "\x1b[32m" if enabled else ""
        self.yellow = "\x1b[33m" if enabled else ""
        self.red = "\x1b[31m" if enabled else ""

    def wrap(self, code: str, text: str) -> str:
        return f"{code}{text}{self.reset}" if self.enabled else text


def rms_color(p: Palette, rms: int) -> str:
    if rms >= 500:
        return p.green
    if rms >= 100:
        return p.yellow
    if rms > 0:
        return p.red
    return p.dim


def bar(p: Palette, rms: int, peak: int, width: int) -> str:
    peak = max(peak, 1)
    filled = int(round(width * min(rms, peak) / peak))
    filled = max(0, min(width, filled))
    return p.wrap(rms_color(p, rms), "#" * filled) + p.wrap(p.dim, "." * (width - filled))


def render_text(report: dict, color: bool = True, width: int = 14) -> str:
    p = Palette(color)
    status = report["status"]
    target = report["target"]
    chains = report["chains"]
    pairs = report["pairs"]

    route = status.get("route", "?")
    mode = status.get("ant_mode", "?")
    role = status.get("ant_role", "?")
    mask = status.get("ant_mask", "?")
    signal = status.get("signal_db", "?")
    hsync = status.get("hsync", "?")
    cvbs = status.get("cvbs", "?")
    frames = status.get("frames", "?")

    lines: list[str] = []
    lines.append(p.wrap(p.bold, "ODJI antenna heatmap") +
                 f"   target={target}  route={route}")
    lines.append(f"mode={mode}  role={role}  mask={mask}  "
                 f"signal={signal} dBm  hsync={hsync}  cvbs={cvbs}  frames={frames}")
    lines.append("")

    peak = max((c["rms"] for c in chains if c["available"]), default=0)
    lines.append(p.wrap(p.cyan, "CHAINS") + p.wrap(p.dim, "  (single-chain RMS x10)"))
    for c in chains:
        if c["available"]:
            lines.append(
                f"  {c['label']:<5} {c['mask_hex']}  {bar(p, c['rms'], peak, width)}  {c['rms']:5d}"
            )
        else:
            lines.append(
                f"  {c['label']:<5} {c['mask_hex']}  {p.wrap(p.dim, '.' * width)}  "
                f"{p.wrap(p.dim, 'n/a (' + c['note'] + ')')}"
            )
    lines.append("")

    lines.append(p.wrap(p.cyan, "PAIRS") + p.wrap(p.dim, "  (2-chain capture, last survey)"))
    if not any(not x.get("missing") for x in pairs):
        lines.append(p.wrap(p.dim, "  no survey data — run ant-survey"))
    else:
        lines.append(f"  {'MASK':<6} {'CHAINS':<12} {'RMS0':>5} {'RMS1':>5} "
                     f"{'CORR':>6} {'SIGN':>4}  VERDICT")
        for x in pairs:
            if x.get("missing"):
                lines.append(f"  {x['mask_hex']:<6} {x['chains']:<12} "
                             f"{'-':>5} {'-':>5} {'-':>6} {'-':>4}  {p.wrap(p.dim, 'no data')}")
                continue
            corr = f"{x['corr']:+d}"
            sign = "+" if x["sign"] > 0 else ("-" if x["sign"] < 0 else "0")
            verdict = x["verdict"]
            vcolor = (p.green if verdict.startswith("coherent") or "strong" in verdict
                      else p.yellow if verdict == "partial" else p.dim)
            lines.append(f"  {x['mask_hex']:<6} {x['chains']:<12} "
                         f"{x['rms0']:5d} {x['rms1']:5d} {corr:>6} {sign:>4}  "
                         f"{p.wrap(vcolor, verdict)}")
    lines.append("")

    bc = report["best_chain"]
    bp = report["best_pair"]
    best_parts = []
    if bc:
        best_parts.append(f"chain={bc['mask_hex']} {bc['label']} ({bc['rms']})")
    if bp:
        best_parts.append(f"pair={bp['mask_hex']} {bp['chains']} "
                          f"(corr {bp['corr']:+d})")
    if best_parts:
        lines.append(p.wrap(p.bold, "BEST") + "  " + "   ".join(best_parts))
    return "\n".join(lines)


# ---------------------------------------------------------------------------
# Sources
# ---------------------------------------------------------------------------
class AppError(Exception):
    pass


def adb_cmd(args: argparse.Namespace, *rest: str) -> list[str]:
    cmd = [args.adb]
    if args.serial:
        cmd += ["-s", args.serial]
    cmd += list(rest)
    return cmd


def run_adb(args: argparse.Namespace, *rest: str, timeout: float = 8.0) -> str:
    cmd = adb_cmd(args, *rest)
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
    except FileNotFoundError as exc:
        raise AppError(f"adb not found: {args.adb}") from exc
    except subprocess.TimeoutExpired as exc:
        raise AppError(f"adb timed out: {' '.join(cmd)}") from exc
    if proc.returncode != 0:
        detail = (proc.stderr or proc.stdout or "").strip()
        raise AppError(f"adb failed ({proc.returncode}): {detail or ' '.join(cmd)}")
    return proc.stdout


def read_text(path: str | None, adb_path: str, args: argparse.Namespace) -> str:
    if path:
        try:
            return Path(path).read_text(encoding="utf-8", errors="replace")
        except OSError as exc:
            raise AppError(f"cannot read {path}: {exc}") from exc
    return run_adb(args, "shell", "cat", adb_path)


def trigger_survey(args: argparse.Namespace) -> None:
    run_adb(args, "shell", f"echo ant-survey >> {ODJI_DIR}/analog.cmd")


def read_report(args: argparse.Namespace) -> dict:
    status_text = read_text(args.status_file, STATUS_PATH, args)
    survey_text = read_text(args.survey_file, SURVEY_PATH, args)
    return build_report(status_text, survey_text)


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------
def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Live antenna heatmap for the ODJI Sparrow2 SDR.",
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument("--status-file", help="read analog.status from this file instead of adb")
    parser.add_argument("--survey-file", help="read ant-survey.csv from this file instead of adb")
    parser.add_argument("--adb", default="adb", help="adb binary (default: adb)")
    parser.add_argument("--serial", help="adb serial (-s) when multiple devices are attached")
    parser.add_argument("--once", action="store_true", help="render one snapshot and exit")
    parser.add_argument("--interval", type=float, default=1.0, help="status poll interval in seconds")
    parser.add_argument("--survey-every", type=float, default=10.0,
                        help="seconds between ant-survey triggers (0 disables)")
    parser.add_argument("--trigger-survey", action="store_true",
                        help="run ant-survey once before the first render")
    parser.add_argument("--no-color", action="store_true", help="disable ANSI colour")
    parser.add_argument("--json", action="store_true", help="print one JSON report and exit")
    parser.add_argument("--width", type=int, default=14, help="bar width (default: 14)")
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    if args.width < 4:
        print("error: --width must be >= 4", file=sys.stderr)
        return 2
    if args.interval <= 0:
        print("error: --interval must be > 0", file=sys.stderr)
        return 2

    color = not args.no_color and sys.stdout.isatty() and not args.json
    try:
        if args.trigger_survey:
            trigger_survey(args)
            time.sleep(0.8)

        if args.json or args.once:
            report = read_report(args)
            if args.json:
                print(json.dumps(report, indent=2, sort_keys=True))
            else:
                print(render_text(report, color=color, width=args.width))
            return 0

        last_survey = time.monotonic()
        while True:
            if args.survey_every > 0 and time.monotonic() - last_survey >= args.survey_every:
                trigger_survey(args)
                last_survey = time.monotonic()
                time.sleep(0.5)
            report = read_report(args)
            if sys.stdout.isatty():
                sys.stdout.write("\x1b[2J\x1b[H")
            print(render_text(report, color=color, width=args.width))
            sys.stdout.flush()
            time.sleep(args.interval)
    except KeyboardInterrupt:
        return 0
    except AppError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
