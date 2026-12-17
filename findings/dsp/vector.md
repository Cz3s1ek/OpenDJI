# CEVA-X Vector Units

Source: `docs/VECTOR.md` of the reference SDK. Tags: **[device]** = ran on hardware and
result checked (example in `examples/vector/`); **[encoding]** = encoding known, behaviour
not separately checked; "inferred" = reading of evidence.

---

## 1. Set-up

The vector examples start with this prologue [device]; those without 64-byte loads omit the
two stride lines:

```asm
S.mov #0x1B,modg            // scalar store saturation off
SC.lbf #0x1,vux             // vector unit on
VB.vlbf #0x0F,vsatmod
VB.vlbf #0x0,vrndx
VB.vlbf #0x0,vrndv
SC.lbf #0x0C,stride0        // 64-byte vector loads
SC.lbf #0x0,stride1
```

- Whether vector instructions also run without `vux` is untested.
- What the stride values mean is not known; set them exactly as shown.
- If a routine spills or restores wide vector registers on the stack via `[sp]`, make sure
  `sp` points into local data memory (`0x00000`–`0x7FFFF`, e.g. `0x7EFFC`) rather than
  external memory [device].

## 2. Register model

- **Two vector units.** Each holds 8 × 32-bit elements of every register, so a full
  register is **64 bytes**, with unit 0 first [device, `vec_unit_move`]. Each unit computes
  on its own elements; a `{8op}` instruction gives **16 × 32-bit** results [device,
  `vec_ops32`].
- **Registers.** A 4-bit register field: `0`–`11` = `vi0`–`vi11`, `12`–`15` = `vo0`–`vo3`.
  The `vo` registers have extension parts and are probably wider accumulators (inferred).
  Also `vc0`–`vc3` (32-bit constants with `l`/`h` halves), `vpr0`–`vpr2` (predicates) and
  `modv0`–`modv2` (modes).
- **Units.** `VA`: multiplies (`vmpy`, `vmpyxp`, `vmac`). `VB`: ALU, moves, shifts, fills,
  mode fields. `LS0`/`LS1`: vector loads. Vector stores are `LS0` only.
- **Mode fields:** `VB.vlbf #imm,FIELD` = `BFF5 ffii` (ii = imm). Fields:

  | Field | Opcode byte `ff` |
  |---|---|
  | `vps0` | `C6` |
  | `vmsn0` | `AC` |
  | `vsatmod` | `C2` |
  | `vrndx` | `CA` |
  | `vrndv` | `9E` |

  [device: executed]

## 3. Loads and stores

| Text | Moves | Pointer | Status |
|---|---|---|---|
| `LS0.vlddw{8dw} (rP)+,viK[0]`, no stride setting | the same 32 bytes into both units | rP += 32 | [device] vec_copy |
| same with `stride0 = 0x0C`, `stride1 = 0` | 64 bytes: unit 0 = rP..rP+31, unit 1 = rP+32..rP+63 | rP += 32 (!) | [device] vec_ld_stride |
| any 4-byte-aligned address (stride setting on) | 64 bytes from that address; **no 64-byte alignment needed** | | [device] vec_ld_offset |
| `... (rP),viK[0]` / `LS1.vlddw` | plain form / LS1 behaves the same (both units, no unit select) | unchanged | [device] vec_add16 / vec_ld_ls1 |
| `... (rP)+s0` | | rP += s0 (`SC.mov #imm,s0`) | [device] vec_ld_memcpy |
| `LS0.vstdw{8dw} viK[0],(rP)` | 64 bytes: unit 0's 8 words, then unit 1's | as loads | [device] vec_unit_move |
| `LS0.vstdw{8dw,concat} viK[0],(rP)+s0` | 64 bytes, same layout | rP += s0 | [device] vec_ld_memcpy |

With the stride setting, the pair `LS1.vlddw{8dw} (r1)+s0` / `LS0.vstdw{8dw,concat} (r0)+s0`
with `s0 = 0x40` copies 64 bytes per step.

Encodings (execution order):

| Text | Cells | Rule |
|---|---|---|
| `LS0.vlddw{8dw} (rP),viK[0]` | `8760+(K>>1)` `4000+(K&1)<<15+P<<3` | `(rP)+`: +0x40; `+s0`: +0xC0; LS1: `A760+..` |
| `LS0.vstdw{8dw} viK[0],(rP)` | `87C0+(K>>3)` `4000+((K>>2)&1)<<15+P<<3` | K = 0, 4, 8; other K: `C7C0+..`, then extension cell `3E00+(K&3)` |

Also `vo` forms use fixed opcodes from [`data/ceva-x-fixed-encodings.csv`](data/ceva-x-fixed-encodings.csv).

## 4. Arithmetic

- `VB.vadd16` / `vsub16` / `vadd32` / `vsub32{8op} viA[0],viB[0],viD[0]`: `viD := viA op viB`
  [device]. The 16-bit forms work on two independent 16-bit lanes per element, with no
  carry between them. The 32-bit forms **wrap** on overflow, also with `vsatmod = 0x0F`.
- `VB.vxor` / `VB.vand{8op} viA[0],viB[0],viD[0]` [device].
- Encoding: opcode `BFE4` (add/sub), `BFE6` (xor), `BFE5` (and); second cell =
  `base + (B & 3) + ((B >> 2) & 1) << 13 + 0x1C + A << 5 + D << 9`. Bases: vadd16 `4000`,
  vsub16 `C000`, vadd32 `0000`, vsub32 `8000`, vxor `4000`, vand `8000`. For B >= 8 the
  opcode gets bit 14 (`FFE4`) and an extension cell `3808` follows.
- `VB.vshift{8op,ar|lg} viA[0],vcN,viD[0]`: every 32-bit element shifted by `vcN`, a signed
  amount (+ left, − right). `ar` right shifts sign-extend, `lg` right shifts zero-fill, and
  left shifts wrap [device, `vec_shift`]. Encoding: `BFD9`,
  `8000 + N<<13 + D<<9 + A<<5 + 0x1C + lg`.
- `VB.vmova{1op} a0,vc0` (`BFF4 6E00`) copies a scalar into `vc0`. `VB.vfill{8op,dw} vcN,viD[0]`
  then fills every element of both units [device, `vec_fill_sub16`].
  `VB.vmovi #imm,vcN` (imm −32..31) [encoding].
- Per-unit writes: `VB.vmova{4op,vu0} a0,vi4[0]` writes a0..a3 into unit 0's elements 0..3
  only; `{4op,vu1} a8,vi4[0]` writes into unit 1 [device, `vec_unit_move`].
- **Real multiply** `VA.vmpy{8op} viA[k]x,viB[m]y,viD[0]` (`vps0 = 0`, `vmsn0 = 3`): result
  word j = A halfword `(2k + hx + j)` × B halfword `(2m + hy + j)`, signed 16×16 → 32, where
  hx/hy = 1 for `h` [device, `vec_mpy`, `vec_mpy_lanes`]. `{8op}` reads 8 halfwords (4
  elements) of each source and writes 8 words.
- **Complex multiply** `VA.vmpyxp{8op,conj} viA[0],viB[0],viD[0]`: element j :=
  A_j × conj(B_j). Elements are packed int16 complex numbers, real part in the low half.
  Each part is `floor(sum >> shift)` wrapped to 16 bits, with **no saturation** at
  `vsatmod = 0x0F` and `vrnd* = 0`. It covers all 8 elements of both units, so **16 complex
  products per instruction** [device, `vec_cmpy_conj`, `vec_cmpy_scale`, `vec_vps_scan`].
  `vps0` sets the shift:

  | vps0 | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 | 16 |
  |---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
  | `>>` | 16 | 15 | 15 | 14 | 13 | 12 | 0 | 0 | 11 | 10 | 9 | 8 | 7 | 6 | 5 | 4 | 0 |

  `0` means every result word is 0, so avoid `vps0` = 6, 7 and 16. Shift = `19 − vps0` for
  `vps0` = 8..15. Encoding: `D6A8+(A>>1)`, `(A&1)<<15 + B<<8 + conj<<4 + D`, `38E0`.
  Machine-readable table: [`data/ceva-x-vps0.csv`](data/ceva-x-vps0.csv).

## 5. Latency and packets

First packet distance at which a dependent instruction reads the new value [device,
`vec_latency`, `vec_latency2`]:

| Producer → consumer | Distance | Read too early, consumer gets |
|---|---|---|
| `VB.vadd32` / `vsub32` / `vshift` → VB | 3 | **0** (not the old value) |
| `VB.vxor` → VB | 2 | |
| `LS0.vlddw` → VB | 1 | |
| VB → `LS0.vstdw` of that register | 1 | |
| `LS0.vstdw` → `LS0.vlddw` of the same bytes | 1 | |
| `VB.vmovi` → `VB.vshift` reading that vc | 3 | the old vc value |
| `VB.vmova{1op} a0,vc0` → `VB.vfill` from vc0 | 2 | the old vc value |
| `VA.vadd32` / `vsub32{8op}` → VB | 4 | the old value |

A `vi` register that is the destination of a VB instruction still in flight reads as 0.
Keep every read of the old value strictly before the write. VA multiply latencies are not
measured; the examples leave 2 NOPs after VA instructions.

- A vector packet costs the same time as a scalar one.
- Vector instructions run back to back in the pack layout and inside `SQ.bkrep` loops
  [device, `vec_loop_pack`].
- A packet of `VB.vadd32 || M0.add || LS0.vlddw || LS1.vlddw` cost about 2 packet times.
  Packets of scalar units only cost one.

## 6. Open questions

- What `stride0` / `stride1` encode, and how `{4dw}` / `{2dw}` loads split between the
  units.
- What `vux` controls, and what happens without it.
- Saturation of `vadd16` / `vsub16`; the `vsatmode` field; the meaning of `vmsn0` and the
  rounding fields; whether `vps0` also scales `VA.vmpy`.
- VA multiply latencies; predicated vector execution (`vcmp` / `?vpr0`).
