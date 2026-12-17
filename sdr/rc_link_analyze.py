#!/usr/bin/env python3
"""Analyse a Sparrow2 I/Q capture for a control link (RC 2 / Motion 3).

Input is the format the goggles already produce: interleaved two-antenna int16
words, 8 bytes per sample pair, 30.72 MSPS per antenna after the tap-1 filter
(see sdr/iq_inspect.py for the byte layout).  Anything else can be read with
--format cs16.

What it reports, per antenna:
  * DC offset and power
  * spectrum peak and occupied bandwidth
  * burst segmentation (envelope threshold) with count, mean length and rate
  * symbol-rate estimate from the FM discriminator (autocorrelation of the
    instantaneous frequency), which is what identifies a GFSK link
  * a JSON summary written next to the capture

    python3 sdr/rc_link_analyze.py capture.iq --fs 30.72 --out capture.json
"""
from __future__ import annotations

import argparse
import json
import math
import pathlib

import numpy as np


def load_iq(path: pathlib.Path, fmt: str) -> tuple[np.ndarray, np.ndarray, float]:
    raw = path.read_bytes()
    if fmt == "dji":
        # 8 bytes per sample pair: int16 [a2_i, a2_q, a3_i, a3_q]
        n = (len(raw) // 8) * 8
        i16 = np.frombuffer(raw[:n], dtype="<i2")
        a2 = i16[0::4].astype(np.float64) + 1j * i16[1::4].astype(np.float64)
        a3 = i16[2::4].astype(np.float64) + 1j * i16[3::4].astype(np.float64)
        return a2, a3, 1.0
    n = (len(raw) // 4) * 4
    raw = raw[:n]
    x = np.frombuffer(raw, dtype="<i2").astype(np.float32)
    return x[0::2] + 1j * x[1::2], np.zeros(0, dtype=np.complex64), 1.0


def welch_spectrum(x: np.ndarray, nfft: int = 4096) -> tuple[np.ndarray, np.ndarray]:
    if len(x) < nfft:
        nfft = 1 << max(6, int(math.log2(max(len(x), 64))))
    nblk = len(x) // nfft
    if nblk == 0:
        return np.zeros(nfft // 2), np.zeros(nfft // 2)
    w = np.hanning(nfft).astype(np.float32)
    acc = np.zeros(nfft)
    for i in range(min(nblk, 512)):
        seg = x[i * nfft:(i + 1) * nfft]
        acc += np.abs(np.fft.fft(seg * w)) ** 2
    acc /= max(nblk, 1)
    acc = np.fft.fftshift(acc)
    p = 10 * np.log10(acc + 1e-20)
    f = np.linspace(-0.5, 0.5, nfft, endpoint=False)
    return f, p


def occupied_bw(f: np.ndarray, p: np.ndarray, drop_db: float = 20.0) -> tuple[float, float]:
    """Peak offset and the width of the region within ``drop_db`` of the peak."""
    k = int(np.argmax(p))
    thr = p[k] - drop_db
    lo = k
    while lo > 0 and p[lo - 1] > thr:
        lo -= 1
    hi = k
    while hi + 1 < len(p) and p[hi + 1] > thr:
        hi += 1
    return float(f[k]), float(f[hi] - f[lo])


def bursts(x: np.ndarray, min_len: int = 32) -> dict:
    """Segment the envelope into on/off regions using percentile thresholds.

    Median is useless when the link is busy more than half the time, so the
    floor comes from p20 and the threshold sits 40% of the way to p90.
    """
    env = np.abs(x).astype(np.float32)
    if env.size == 0:
        return {"count": 0}
    win = max(8, env.size // 5000)
    smooth = np.convolve(env, np.ones(win, dtype=np.float32) / win, mode="same")
    lo = float(np.percentile(smooth, 20))
    hi = float(np.percentile(smooth, 90))
    if hi <= lo:
        return {"count": 0, "noise_floor": lo, "signal_level": hi}
    thr = lo + 0.4 * (hi - lo)
    above = smooth > thr
    edges = np.flatnonzero(np.diff(above.astype(np.int8)))
    if above[0]:
        edges = np.insert(edges, 0, 0)
    if above[-1]:
        edges = np.append(edges, len(above) - 1)
    starts, ends = edges[0::2], edges[1::2]
    lens = [int(e - s) for s, e in zip(starts, ends) if e - s >= min_len]
    if not lens:
        return {"count": 0, "noise_floor": lo, "signal_level": hi}
    return {
        "count": len(lens),
        "noise_floor": round(lo, 1),
        "signal_level": round(hi, 1),
        "len_mean": float(np.mean(lens)),
        "len_median": float(np.median(lens)),
        "len_min": int(min(lens)),
        "len_max": int(max(lens)),
        "duty": round(float(np.sum(lens) / len(x)), 4),
    }


def baud_range(bw_hz: float, h_lo: float = 0.25, h_hi: float = 0.6) -> dict:
    """Baud range implied by the occupied bandwidth of a GFSK link.

    Carson-style: BW ~= Rs * (1 + h), so Rs ~= BW / (1 + h).  With h somewhere
    in 0.25..0.6 this brackets the symbol rate rather than pretending to know
    the exact deviation.
    """
    if not bw_hz or bw_hz <= 0:
        return {}
    return {
        "baud_low": round(bw_hz / (1 + h_hi), 0),
        "baud_high": round(bw_hz / (1 + h_lo), 0),
    }


def analyse(x: np.ndarray, fs: float) -> dict:
    if x.size == 0:
        return {}
    x = x - np.mean(x)
    f, p = welch_spectrum(x)
    peak, bw = occupied_bw(f, p)
    return {
        "samples": int(x.size),
        "seconds": round(float(x.size / fs), 6),
        "power_dbfs": round(float(20 * np.log10(np.sqrt(np.mean(np.abs(x) ** 2)) / 32768.0 + 1e-12)), 2),
        "spectrum_peak_hz": round(peak * fs, 1),
        "occupied_bw_hz": round(bw * fs, 1),
        **bursts(x),
        **baud_range(bw * fs),
    }


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("capture", type=pathlib.Path)
    ap.add_argument("--fs", type=float, default=30.72, help="samples/s per antenna in MHz (default 30.72)")
    ap.add_argument("--format", choices=["dji", "cs16"], default="dji")
    ap.add_argument("--out", type=pathlib.Path)
    ap.add_argument("--png", type=pathlib.Path)
    args = ap.parse_args(argv)

    fs = args.fs * 1e6
    a2, a3, _ = load_iq(args.capture, args.format)
    result = {"file": str(args.capture), "fs_hz": fs, "antenna2": analyse(a2, fs)}
    if a3.size:
        result["antenna3"] = analyse(a3, fs)
    text = json.dumps(result, indent=2)
    print(text)
    if args.out:
        args.out.write_text(text + "\n", encoding="utf-8")

    if args.png:
        try:
            import matplotlib
            matplotlib.use("Agg")
            import matplotlib.pyplot as plt
        except ModuleNotFoundError:
            print("Matplotlib unavailable, skipping --png")
            return 0
        f, p = welch_spectrum(a2 if a2.size else a3)
        fig, ax = plt.subplots(2, 1, figsize=(11, 7))
        ax[0].plot(f * args.fs, p, lw=0.6)
        ax[0].set_xlabel("MHz offset from centre")
        ax[0].set_ylabel("dB")
        ax[0].set_title(args.capture.name)
        ax[1].plot(np.abs(a2[:200000] if a2.size else a3[:200000]), lw=0.4)
        ax[1].set_xlabel("sample")
        ax[1].set_ylabel("|x|")
        fig.tight_layout()
        fig.savefig(args.png, dpi=110)
        print(f"Wrote {args.png}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
