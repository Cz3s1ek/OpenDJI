# CEVA-X Instruction Set Reference

Source: `docs/ISA.md`, `cevax/codec.py`, `cevax/forms.py`, `cevax/fixed.py` of the reference
SDK.

Evidence tags:

- **[device]** — instruction ran on hardware and the result was checked; the named
  `examples/` program is the test.
- **[encoding]** — encoding is known from the bit layout but its behaviour was not
  checked separately.

Every instruction's full bit-field layout is in
[`data/ceva-x-forms.csv`](data/ceva-x-forms.csv); exact one-off encodings are in
[`data/ceva-x-fixed-encodings.csv`](data/ceva-x-fixed-encodings.csv).

---

## 1. Core identity

CEVA-X family VLIW DSP: scalar side (address unit, two multiply/ALU units, move/shift unit,
two load/store units, sequencer) and two vector units. `SC.mov version,rN` reads
`0x4500131F`.

## 2. Execution model

- Code is a stream of **16-bit cells**, stored little-endian. An instruction is 1–4 cells.
  Long immediates and absolute addresses use an `F8xx` prefix cell.
- **Line reversal.** A 16-byte line (8 cells) executes **from its highest-address cell down
  to its lowest**. Lines execute upward. Logical (execution-order) byte address of memory
  byte address `m`:

  ```text
  lmap(m) = (m & ~0xF) | (0xE - (m & 0xF))
  ```

  The mapping is its own inverse. Inside a multi-cell instruction the opcode cell runs first,
  so it sits at the higher address. Docs and tools write cells in **execution order** unless
  they say "memory order".
- **Packet**: the set of instructions issued together. Bit 14 of an instruction's opcode cell
  means "the packet continues": the next instruction or an extension cell belongs to the
  same packet. Several instructions in one packet need different units.
- **Taken branch cancels the cells below it in its own line.** A safe halt is `3007`
  (a branch to itself) alone in an all-NOP line; `halt` and the line layout produce that.
- **Eight 4-cell `SC.mov #imm32` back to back stalled the core.** Space them with NOPs; the
  line layout does this automatically.

### 2.1 Units (instruction prefixes)

| Prefix | Unit |
|---|---|
| `SC` | scalar/address: r0-r7, g0-g7, compares, pointer arithmetic, core-register access |
| `S` | move/shift: immediates, shifts, logic, mode registers |
| `M0`, `M1` | multiply/ALU units |
| `LS0`, `LS1` | load/store (LS1 loads only for vectors) |
| `SQ` | sequencer: loops, branches, calls, interrupts, `nop` |
| `VA`, `VB`, `VM` | vector units: multiplies (VA), ALU/moves/shifts (VB), others (VM) |

### 2.2 Registers

- `r0`–`r7`: 32-bit address registers; `g0`–`g7`: general registers.
- `a0`–`a15`: accumulators; `aNl` / `aNh`: 16-bit halves read by multipliers.
- Predicates: `prg0`–`prg2`, `prs0`–`prs3`, `pr0`–`pr3`. Loop counter: `lci0`.
- Modes: `modg`, `mod0`–`mod4`, `modu0`–`modu3`, `modp`, `modpb`.
- Steps: `s0`–`s3`. Stack pointer: `sp`.
- Vector: `vi0`–`vi11`, `vo0`–`vo3`, `vc0`–`vc3`, `vpr0`–`vpr2`, `modv0`–`modv2`
  (see [`vector.md`](vector.md)).

## 3. Instruction reference

### 3.1 Constants and pointers

| Syntax | Cells | Encoding / effect | Status |
|---|---|---|---|
| `SC.mov #imm32,REG` / `SC.mov{12} #imm12,REG` | 4 (`F80p hi16 B3B4/B3B5 X`) or 2 (`B3B4/B3B5 X` for 12-bit imm) | REG := imm. `p = imm >> 28`; `hi16 = (imm >> 12) & 0xFFFF`; opcode `B3B5` when imm bit 11 is set; `X = ((imm & 0x7FF) << 5) \| R`. R: r0-7=0-7, g0-7=8-15, modu0-3=16-19, mod4=22, mod3=23, s0-3=24-27, mod0=28, mod1=29, mod2=30, sp=31. Example: `SC.mov #0x63100,r0` = `F800 0063 B3B4 2000` | [device] r0-r7, g, s0 |
| `S.mov #imm32,aN` / `S.mov{u} #imm32,aN` | 4 (`F8xx hi 8DEC/8DED pay`) | aN := imm32, signed or `{u}` unsigned. Prefix `F800 \| ((imm >> 27) & 0x1F)`; `hi = (imm >> 11) & 0xFFFF`; opcode `8DEC \| ((imm >> 10) & 1)`; `pay = ((imm >> 8) & 3) << 14 \| u << 13 \| 1 << 12 \| N << 8 \| (imm & 0xFF)`. Example: `S.mov #0x89ABCDEF,a1` = `F811 3579 8DED 51EF` | [device] 01, 05, 06 |
| `SC.adds rA,#imm,rD` | 1 cell (e.g. `0455` = r5 += 4); 2-cell form `B390` exists | rD := rA + imm (6-bit immediate) | [device] 05 |
| `SC.mov aN,rM` / `aN,gM` / `aN,sp` | 1 cell (`0F10` = a0 → r1; `0F80`/g family) or 2 cells (`B3D8`, `aN << 5 \| R`) | accumulator → address/general/sp register | [device] |
| `SC.mov r/g,r/g` | 1 cell (`0E00 \| dst<<4 \| src`; cross-type opcode bits 0E08/0E80/0E88) | register-to-register move | [device] |
| `S.mov aS,aD` | 1 cell `1300 \| D<<4 \| S` | accumulator-to-accumulator move | [device] |

Register field for `SC.mov aN,REG`: `r0-7=0-7`, `g0-7=8-15`, `modu0-3=16-19`, `mod4=22`,
`mod3=23`, `s0-3=24-27`, `mod0=28`, `mod1=29`, `mod2=30`, `sp=31`.

### 3.2 Loads and stores (32-bit words, byte addresses)

| Syntax | Cells | Encoding / effect | Status |
|---|---|---|---|
| `LS0.ld{dw} (rN),aM` / `(rN)+` | 1 cell (`4214` = (r2)→a4) or 2 cells (`8720 …`) | aM := word at rN; `+` then rN += 4 | [device] 10, 11, 12 |
| `LS0.ld{dw,u} (rN)+,aM` | 2 cells (`8720 8646` for r0→a3) | as above, unsigned (`{u}` is part of the 2-cell form) | [device] 10, 11, 12 |
| `LS0.st{dw} aY,(rN)` / `(rN)+` | 1 cell for a0–a7: `4800 \| 0x40·inc \| (N >> 1) << 4 \| (N & 1) << 3 \| Y`; `4869` = a1 → (r5)+ | word at rN := aY | [device] all examples |
| `LS0.st{dw} rY,(rN)` / `gY,(rN)` | 1 cell (`5E28` = r0 → (r5)) | store address/general register | [device] |
| `LS0.st{dw} aY,(rN)+,?PRED` | `8x38 pay`: PRED in opcode bits 8–10 (prs0-3=0-3, prg0-2=4-6); `8638 026E` = a1 → (r5)+ if prg2 | store only if PRED true. If false nothing is stored and rN is not incremented | [device] 02 |

Increment (`+`) always adds 4 for scalar 32-bit loads/stores. The exact long forms for
registers and `g` stores are in `data/ceva-x-forms.csv`.

### 3.3 Arithmetic

| Syntax | Cells | Encoding / effect | Status |
|---|---|---|---|
| `M0.add aA,aB,aD` / `M0.sub aA,aB,aD` | 2 (`89E6 X`) | `X = add·0x4000 \| D << 8 \| B << 4 \| A`; full 32-bit add/sub (`aD := aA - aB` for sub) | [device] 01, 10 |
| `M0.add aA,#imm,aD` / `M0.sub aA,#imm,aD` | 2 (`89E9 X` / `89E8 X`) | add/sub an 8-bit immediate | [device] 03 (PITFALLS says 6-bit for `M0.cmp`; verify width per form) |
| `M1.add`, `M1.sub` | 2 (`8BE6`) | same as M0 on the second unit | [encoding] |
| `M0.mac aAx,aBx,aD` | 2 (`89CC pay`, e.g. `C143` = a3l × a4l + a1 → a1) | aD += aA.half × aB.half, signed 16×16. `x` = `l` or `h`; `{su}` `{us}` `{uu}` select sign mode | [device] 11, 21 |
| `M0.mpy aAx,aBx,aD` | 2 (`89D8` with same payload as M0.mac) | aD := aA.half × aB.half, signed 16×16 → 32 | [device] 21 |
| `M0.mpy{2b} aAl,aBl,aD` | 2 (`89E4 pay`) | **two byte lanes**, not 16-bit multiply: `(byte1 × byte1) << 16 \| (byte0 × byte0)` | [device] 21 |
| `M0.abs{dw} aA,aD` / `M0.neg aA,aD` | 2 (`89EA pay`) | absolute value / negate | [device] abs |
| `S.shift{dw,ar} aA,#imm,aD` | 2 (`8DCE pay`; imm −64..63) | 32-bit shift: **positive = left, negative = arithmetic right** | [device] 20 |
| `S.shift{dw,ar} aN,#imm,aN` | 1 (`1Axy`; x = imm −8..7, y = N) | in-place shift | [device] 20 |
| `S.shift{dw,lg} aA,#imm,aD` | 2 (`8DCE` with lg bit) | logical: right shifts fill zeros | [device] |
| `S.and aS,aD` / `S.or aS,aD` / `S.xor aS,aD` | 1 (`1700`, `1900`, `1E00`) | 32-bit; **destination is the second register**: `aD := aD op aS` | [device] 21 |

### 3.4 Compares, predicates, loops, branches

| Syntax | Cells | Encoding / effect | Status |
|---|---|---|---|
| `SC.cmpzs{eq} rN,PRED` / `{neq}` | 1 (`0962` = r2 → prg2) | PRED := (rN == 0) / (rN != 0) | [device] 02 |
| `S.cmp{eq} aN,#0x0,prP` | 2 (`8DC6`, `P << 8 \| N`; P=0-3, N=0-15) | prP := (aN == 0) | [device] |
| `SC.tsts{bit} g1,#0x1D,prs0` | 2 (`B3D4 03A9`) | prs0 := bit 29 of g1 | [device] |
| `SQ.mov aN,lci0` | 2 (`9E80 pay`, pay = N << 10 \| `9F`) | lci0 := aN. Low 5 bits of pay are a predicate; `1F` = always | [device] 03 |
| `SQ.bkrep lci0,LABEL` | 2 (`9C40 \| (d/2 >> 9)`, `(d/2 & 0x1FF) << 7 \| 07`; d = LABEL − pc, 0..0xFFE) | hardware loop over instructions up to and including LABEL, run **lci0 + 1 times**. Loop rules: [`pitfalls.md`](pitfalls.md) §5 | [device] 03, 10–14 |
| `SQ.modlci lci0<<1+1` | 1 (`3C84`) | lci0 := 2·lci0 + 1 | [device] 04 |
| `SQ.br{nt\|t[,dsN]} ADDR[,?PRED]` | 4 (`F800`, `ADDR>>15`, `9B00 \| t<<5 \| ADDR[14:10]`, `ADDR[9:1]<<7 \| ds<<5 \| P`) | absolute branch, any direction. P: pr0-3=0-3, prs0-3=10-13, prg0-2=14-16, always=1F. `{t}`/`{nt}` static prediction; optional `{ds1}` `{ds2}` `{ds4}` delay slots | [device] |
| `SQ.call{t[,dsN]} ADDR` | 4 (`F800`, `ADDR>>15`, `9B60 \| ADDR[14:10]`, `ADDR[9:1]<<7 \| ds<<5 \| 1F`) | absolute call (optional delay slots) | [device] |
| `SQ.brr{..} LABEL[,?PRED]` / `SQ.callr{..}` | 2 (`9A80/9AA0/9AE0`, `(d/2)<<7 \| ds<<5 \| P`; d=0..0x3FE) or 4 `{..,ext}` (`F8xx YYYY`, `9A80 \| sub<<5 \| lo14[13:9]`, `lo14[8:0]<<7 \| ds<<5 \| P`; 38-bit signed halfword displacement relative to `F8xx`, forward or backward) | PC-relative branch/call; `{ds1}` `{ds2}` `{ds4}` delay slots | [device] 4-cell `{ext}` forward & backward; short halt `3007` |
| `SQ.ret` / `LS0.push lr` / `LS0.pop lr` | 1 each (`3C1F` / `5C90` / `5C10`) | return / push & pop link register | [device] |
| `SQ.dint` / `SQ.eint` | 2 (`9C80 0000` / `9C80 0001`) | disable/enable interrupts | [device] |
| `SQ.set #0x3F,imask` / `SQ.rst #0x0F,ipendt` | 2 (`9E00 083F` / `9E00 610F`) | set interrupt mask bits / clear pending bits | [device] |

### 3.5 Modes and core registers

| Syntax | Cells | Encoding / effect | Status |
|---|---|---|---|
| `S.mov #imm16,modg` | 2 (`8DE2 imm`) | modg := imm. **`S.mov #0x1B,modg` turns store saturation off** (PITFALLS §1) | [device] 06 |
| `SC.out{dw,cpm} gN,(rM)` / `SC.in{dw,cpm} (rM),gN` | 2 (`B3B9 pay` / `B3B8 pay`) | write/read a core register in CPM space at address rM ([`core.md`](core.md)) | [device] 30, 31 |
| `SC.mov modp,rN` / `SC.mov modpb,rN` | 2 | read interrupt mask/pending registers | [device] |

### 3.6 System and vector setup encodings

The encoder has exact one-off encodings that ran on hardware (full list:
[`data/ceva-x-fixed-encodings.csv`](data/ceva-x-fixed-encodings.csv)):
`SC.in/out{dw,cpm}`, `SC.tsts{bit}`, `SC.mov modp/modpb,rN`, `SQ.dint/eint`,
`SQ.set #0x3F,imask`, `SQ.rst #0x0F,ipendt`, `SQ.ret`, `LS0.push/pop lr`,
`SQ.modlci lci0<<1+1`, `SC.lbf #imm,{vux|stride0|stride1}`, `VB.vmova` forms,
`VA.vmpy` forms, `LS0.vstdw{8dw,concat}` and the `VB.vlbf` field variants.
Vector instruction encodings and semantics are in [`vector.md`](vector.md).

### 3.7 Other cells

| Syntax | Cells |
|---|---|
| `nop` | `3CA0` |
| `halt` | `3007` (branch to itself) |

## 4. Not known yet

- A readable cycle counter: none found; profiler registers CPM `0x308`/`0x30C` read 0.
- Floating point: none usable.

Fields left open by the source: complete decoding of vector instructions beyond the
documented subset, `SQ.trap3` sequencing, some packet-control `0x3Dxx`/`F4xx`/`FBxx`
forms, and the `SC.lbf` register meanings (see [`vector.md`](vector.md) §6). Unknown cells
decode as `.cells XXXX` in the reference disassembler.
