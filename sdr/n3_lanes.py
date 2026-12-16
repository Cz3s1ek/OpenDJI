#!/usr/bin/env python3
"""Offline N3 DMA audit. Supply the actual capture layout, never infer from size."""
import argparse
import json
from pathlib import Path

import numpy as np


def audit(data, layout):
    if not data or len(data) % 8:
        raise ValueError("expected nonempty eight-byte DMA records")
    if layout not in ("iq8x4", "iq16x2"):
        raise ValueError(layout)
    quad = layout == "iq8x4"
    raw = np.frombuffer(data, "i1" if quad else "<i2").reshape(-1, 4 if quad else 2, 2)
    x = raw[:, :, 0].astype(float) + 1j * raw[:, :, 1]
    result = {"layout": layout, "samples": len(x),
              "nonzero": np.count_nonzero(x, axis=0).tolist(),
              "ac_rms": np.round(np.std(x, axis=0), 4).tolist()}
    # A stretch of sign-like Q bytes across all four candidates is consistent
    # with a 16-bit layout. Neither a layout change nor RF activity is proven.
    suspicious = []
    # Exclude embedded IPC/test headers and 12-bit samples stored in i16.
    result["sentinel_header"] = data.startswith(bytes.fromhex("efbeaddebebafeca"))
    simultaneous = 0
    if quad:
        for i in range(0, len(x), 1024):
            chunk = raw[i:i+1024]
            if len(chunk) < 256:
                continue
            high = chunk[:, :, 1]
            sign_extended = np.array_equal(high, chunk[:, :, 0] >> 7)
            if sign_extended or (high.min() >= -8 and high.max() <= 7 and
                                 np.all(chunk[:, :, 0].std(axis=0) > 3)):
                if suspicious and suspicious[-1][1] == i:
                    suspicious[-1][1] += len(chunk)
                else:
                    suspicious.append([i, i+len(chunk)])
            elif np.all(chunk.std(axis=0) > 0):
                simultaneous += 1
        result["possible_iq16_ranges"] = suspicious
        result["varying_quad_windows"] = simultaneous
    x -= x.mean(axis=0)
    pairs = {}
    for i in range(x.shape[1]):
        for j in range(i+1, x.shape[1]):
            a, b = x[:, i], x[:, j]
            den = np.sqrt(np.vdot(a, a).real * np.vdot(b, b).real)
            pairs[f"{i},{j}"] = round(float(abs(np.vdot(a, b)) / den), 5) if den else None
    result["abs_complex_corr"] = pairs
    result["four_varying_lanes_candidate"] = bool(
        quad and simultaneous and not suspicious and not result["sentinel_header"] and
        all(value is not None and value < 1 for value in pairs.values()))
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("layout", choices=("iq8x4", "iq16x2"))
    parser.add_argument("captures", nargs="+", type=Path)
    args = parser.parse_args()
    for path in args.captures:
        print(json.dumps({"file": path.name, **audit(path.read_bytes(), args.layout)}))
