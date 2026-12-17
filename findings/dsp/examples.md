# CEVA-X Examples and Device Results

All 35 programs in the reference tree's `examples/` and `examples/vector/` assembled,
disassembled and re-encoded in its self-test. The scalar cases carry expected output words
from real hardware in the source comments; the vector cases carry expected 64-byte outputs.
The test suite (`tests/test_sdk.py`) simulates the 10 scalar examples it covers and checked
`OK` on 2026-12-15.

Full index with layout and headline result:
[`data/ceva-x-examples.csv`](data/ceva-x-examples.csv).

---

## 1. Scalar examples

| Program | What it demonstrates |
|---|---|
| `01_sub.s` | 32-bit immediates into accumulators, `M0.sub` both operand orders |
| `02_predicate.s` | `SC.cmpzs` into predicate, predicated store skips and does not post-increment |
| `03_loop.s` | Hardware loop `SQ.bkrep`: `lci0 = 3` runs 4 passes |
| `04_loop_modlci.s` | `SQ.modlci lci0<<1+1` turns 3 into 7 → 8 passes |
| `05_imm_saturation.s` | signed and `{u}` immediates; after reset `0x89ABCDEF` stores as `0x7FFFFFFF` |
| `06_imm_nosat.s` | `S.mov #0x1B,modg` disables store saturation |
| `07_pack.s` | Pack layout: three stores in one line, source order = execution order |
| `10_sum.s` | Running sum of 8 words with a loop (expected `1,3,6,10,15,21,28,36`) |
| `11_dot.s` | Dot product with `M0.mac` in a loop |
| `12_copy.s` | 8-word copy with load/wait/store; exercises bit-31 data with saturation off |
| `13_loop_width.s` | Loop counter is 16 bits: `lci0 = 0x30001` runs 2 passes |
| `14_loop_end.s` | Two packets after loop's last instruction run every pass; one-instruction body does not loop |
| `20_shift_unpack.s` | `S.shift{dw,ar}` direction/sign, sign masks, packed int16 unpack (`(w<<16)>>16`, `w>>16`) |
| `21_logic_mul.s` | `S.xor`/`S.and` destination semantics, `M0.mpy`, `M0.mpy{2b}` byte lanes, `M0.mac` |
| `22_no_interlocks.s` | Back-to-back dependent instructions read the OLD values |
| `30_dma_in.s` | Data DMA external → internal (`0x1C000000`) moves 256 bytes, poll busy |
| `31_dma_out.s` | Data DMA internal → external (`0x5C000000`) moves 256 bytes |

Device-result highlights:

- `10_sum` result `0x40 = 1,3,6,10,15,21,28,36,-`.
- `12_copy` copies `0x89ABCDEF`, `0xFFFFFFFF`, `0x80000000`, `0x7FFFFFFF` intact only with
  `modg = 0x1B`.
- `21_logic_mul` results include `0x1D3B5977` (xor), `0x10000000` (and), `0x12345678`
  (`& -1` unchanged), `0x6260060` (`0x1234×0x5678`), `0xFFFFFFEB` (`-3×7`), `0x60C1860`
  (`mpy{2b}` byte lanes), `0x626004B` (`mac`).
- `20_shift_unpack` results show `+4` shifts left, `-4` arithmetic-right, negative sign
  mask `-1`, positive `0`, and packed halves unpacking exactly.

## 2. Vector examples

| Program | What it demonstrates |
|---|---|
| `vector/vec_add16.s` | `VB.vadd16{8op}` lane-wise 16-bit add, no carry between lanes |
| `vector/vec_cmpy_conj.s` | `VA.vmpyxp{8op,conj}` packed int16 complex multiply, `vps0 = 8` → `>>11` |
| `vector/vec_cmpy_scale.s` | `vps0` shift scan: 0 → >>16, 4 → >>13, 12 → >>7, 15 → >>4, floor/wrap |
| `vector/vec_copy.s` | `LS0.vlddw{8dw}` reads 32 B; 64-B store duplicates without stride; `r0 += 32` |
| `vector/vec_fill_sub16.s` | `VB.vmova{1op}` + `VB.vfill` broadcast and `VB.vsub16` |
| `vector/vec_latency.s` | Vector latency table: VB→VB, vmovi→vshift 3, load→VB 1, VB→store 1 |
| `vector/vec_latency2.s` | What too-early reads return (0 for add32/shift; old values for vc/VA) |
| `vector/vec_ld_ls1.s` | `LS1.vlddw` fills both units like LS0, no unit select, pointer unchanged |
| `vector/vec_ld_memcpy.s` | `LS1.vlddw (r1)+s0` + `LS0.vstdw{8dw,concat} (r0)+s0`, `s0=0x40` = 64 B/step |
| `vector/vec_ld_offset.s` | 64-byte loads work from +32, +8, +4 unaligned addresses |
| `vector/vec_ld_stride.s` | `stride0=0x0C, stride1=0` loads 64 B into units 0/1; `r0 += 32` not 64 |
| `vector/vec_loop_pack.s` | Vector instructions in pack layout inside `SQ.bkrep` loop, streaming 64 B |
| `vector/vec_mpy_lanes.s` | `VA.vmpy vi1[2]l,vi2[0]h` start-element/start-half selection |
| `vector/vec_mpy.s` | `VA.vmpy{8op}` signed 16×16→32 over 8 halfwords per unit |
| `vector/vec_ops32.s` | 32-bit add/sub/xor/and on both units; add/sub wrap |
| `vector/vec_shift.s` | `VB.vshift{8op,ar/lg}` signed amount: + left, − right; ar sign-extends, lg zero-fills |
| `vector/vec_unit_move.s` | `VB.vmova{4op,vu0/vu1}` per-unit writes; store writes unit 0 then unit 1 |
| `vector/vec_vps_scan.s` | `vps0` shift scan: `19 - vps0` for 8..15; 6, 7, 16 yield zero |

Device-result highlights:

- `vec_copy` expected output shows the 8 input words repeated in the second 32 bytes and the
  destination pointer at `0x7C` holding `0x00063120`.
- `vec_ld_stride` stores 16 words including the next 32 bytes as unit 1, with `r0` ending at
  `0x63120` (pointer only advanced 32).
- `vec_cmpy_conj` expected 16 complex products repeated identically in both units.
- `vec_vps_scan` shows all-zero blocks for `vps0` = 6, 7, 16.

## 3. Example layouts and constraints

- Examples with `// layout: pack` in the header are assembled with `--layout pack` and
  `--base 0x1000` in the test loop; the rest use `line`.
- `14_loop_end.s` requires `--allow-loop-tail` because it deliberately shows what runs in
  the loop tail.
- `30_dma_in.s` / `31_dma_out.s` use external addresses around `0x7325A000` and internal
  buffers at `0x64000` / `0x64400` (device-run addresses).
- Vector examples' results occupy fixed absolute addresses (`0x40`, `0x64000`, etc.) on the
  bench unit.
