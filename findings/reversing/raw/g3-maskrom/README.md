# Sparrow2 mask-ROM analysis — raw Ghidra output

Source material behind [Sparrow2 report](../../../sdr/sparrow2-maskrom-and-bootrom.md).

- [`FINDINGS.md`](FINDINGS.md) — the analysis write-up as produced
- `findings.txt` — every string/literal reference with the surrounding decompiled C
- `callees.txt` — decompiled key/AES/efuse callees
- `functions.csv` — function list with addresses and sizes
- `decompiled/` — one file per function (`0x<addr>_FUN_<addr>.c`)

Target: `g3-lk.bin`, flat binary at base `0x61100000`, `ARM:LE:32:v7`
(Cortex-M7, Thumb-2), Ghidra 12.2 headless.
