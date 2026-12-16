#!/usr/bin/env python3
"""Read n3_replay.sh logs after the timed run has finished on the N3."""
import csv
import math
import statistics
import sys
from pathlib import Path


def summarize(path):
    lines = Path(path).read_text().splitlines()
    legacy = "field,edge_us,ready_us,color,rows"
    header = legacy + ",interpolated,held,blank"
    detailed = header in lines
    start = lines.index(header if detailed else legacy) + 1
    rows = [tuple(map(int, row)) for row in csv.reader(lines[start:])]
    if len(rows) != 1799 or any(len(row) != (8 if detailed else 5) for row in rows):
        raise ValueError(f"{path}: expected 1799 complete NTSC records")
    ids, edges, ready, colors, heights, *repairs = zip(*rows)
    if detailed and any(min(row[4:]) < 0 or sum(row[4:]) != 240 for row in rows):
        raise ValueError(f"{path}: invalid NTSC row counts")
    if list(ids) != list(range(1, 1800)):
        raise ValueError(f"{path}: missing or duplicate field")
    for times in edges, ready:
        if any(a >= b for a, b in zip(times, times[1:])):
            raise ValueError(f"{path}: nonmonotonic trace")
    lag = sorted(r - e for r, e in zip(ready, edges))
    if lag[0] < 0:
        raise ValueError(f"{path}: ready before source edge")
    return [Path(path).stem, len(rows), round(1e6*(len(rows)-1)/(ready[-1]-ready[0]), 3),
            sum(t > 16683 for t in lag), statistics.median(lag),
            lag[math.ceil(0.95 * len(lag))-1], lag[-1],
            sum(c == 1 for c in colors), min(heights),
            *([sum(column) for column in repairs] if detailed else ["", "", ""])]


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit("usage: n3_replay_summary.py run.log [run2.log ...]")
    out = csv.writer(sys.stdout, lineterminator="\n")
    out.writerow(["run", "fields", "fields_per_s", "late", "median_us", "p95_us",
                  "max_us", "color_fields", "min_rows", "interpolated", "held", "blank"])
    for filename in sys.argv[1:]:
        out.writerow(summarize(filename))
