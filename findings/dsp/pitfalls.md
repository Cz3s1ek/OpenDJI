# CEVA-X Pitfalls

Every item was found on hardware, most by a program that gave a wrong result. Source:
`docs/PITFALLS.md` of the reference SDK.

---

## 1. Store saturation is on after reset

After reset, storing an accumulator whose value does not fit a signed 32-bit word writes
`0x7FFFFFFF`. This includes `S.mov #0x89ABCDEF,aN` and a `{u}` load of a word with bit 31
set.

Put `S.mov #0x1B,modg` first in every program that moves full 32-bit words. `S.mov #0x0,modg`,
`mod0 := 0` and `mod2 := 0` do **not** turn it off.

Examples `05_imm_saturation.s` and `06_imm_nosat.s` show both cases.

## 2. Line reversal

Each 16-byte line executes from its **highest-address cell down**. Never place several
instructions in one line by hand without thinking about the order. The assembler's `line`
layout puts each instruction in its own line; `pack` layout packs them in the right order.
See [`isa.md`](isa.md) §2.

## 3. Hidden predicates

Many `SQ` instructions carry a predicate field even when the text shows none. For example,
`SQ.mov a2,lci0` with predicate `04` (`prg0`, false after reset) skips the write and the loop
then runs once. Predicate `1F` (always) works. The assembler always emits `1F`; hand-written
cells must use `1F`.

## 4. No interlocks

The pipeline never stalls for a dependency. An instruction that reads a register too soon
after the instruction that writes it gets the **old** value (`22_no_interlocks.s`). The
table gives the first packet distance at which the consumer sees the new value; distance 1
= the next packet.

| Producer → consumer | Distance |
|---|---|
| `M0` / `M1` / `S` result → any unit (safe rule) | 5 |
| `M0.add` / `M0.sub` → `SC.mov aN,rN` | 4 |
| `LS0.ld{dw}` into aN → `SC.mov aN,rN`; into rN → `SC.mov` / `SC.cmpzs` | 4 (5 used as safe rule) |
| `S.mov #imm,aN` → a reader | 4 |
| `S.and` → `SC.mov aN,rN` | 3 |
| `SC.mov #imm,rN` → a reader | 3 |
| `SC.adds` → reader of result | 3; as address of an `LS0` load, 2 |
| `SC.mov aN,rN` → `SC.cmpzs` / `SC.adds` | 2 |
| `SC.cmpzs` → store predicated on its result | 1 (2 used as safe rule) |
| `M0.add` → `LS0.st` of that register; `S.mov rN,aN` → `LS0.st` | 1 |
| pointer post-increment `(rN)+` → next use of rN | 1 |
| any result → `SQ.mov aN,lci0` | result's distance **+ 3** (sequencer reads early) |

With only 2 packets between `S.mov #n,a12` and `SQ.mov a12,lci0`, the loop count was still
the reset value 0, so the loop ran once. Vector latencies are in [`vector.md`](vector.md) §5.
The reference simulator (`cevax/sim.py`) flags every scalar read that comes too early.

Also measured:

- `S.and aX,aY` writes **aY** (`aY := aX & aY`); so does `S.xor`.
- `M0.sub aX,aY,aZ` gives `aZ := aX - aY`.
- `S.shift{dw,lg}` acts on 32 bits: `(x << 22) >>lg 22` = `x & 0x3FF`.
- Immediates of `S.and`, `SC.adds` and `M0.cmp` are 6 bits (`0..0x3F`). For wider masks,
  load them with `S.mov #imm,aN` and use `S.and aN,aM`.
- The scalar shift's sign comes from bit 31, even when the accumulator was loaded
  zero-extended. So `(w << 16) >> 16` and `w >> 16` unpack the int16 halves of a word
  exactly (`20_shift_unpack.s`).

## 5. Hardware loop rules (`SQ.bkrep`)

- The loop runs **lci0 + 1 times**. Only the low **16 bits** of lci0 count:
  `lci0 = 0x30001` runs 2 passes (`13_loop_width.s`). For longer loops nest them: an outer
  loop keeps its count while its body sets lci0 for an inner one.
- **The two packets after the loop's last instruction run on every pass** (once per pass,
  like delay slots of the loop-back), wherever the end sits in its line (`14_loop_end.s`).
  Put two `nop` after the last instruction. The assembler refuses anything else there unless
  `--allow-loop-tail`. Each pass therefore costs its body plus two packets.
- **A body of one instruction does not loop.** Neither does a body `nop, label: nop`.
  Working shape:

  ```asm
  SQ.bkrep lci0,end
  nop
  nop
  end: <a real instruction>
  nop
  nop
  ```

- Branching out of a running loop is untested; the simulator treats it as an error.
- The sequencer reads lci0's source early: see §4.

## 6. Packets (several instructions issued together)

- Several instructions in one packet work, with one instruction per unit (SQ, SC, S, L, M0,
  M1, LS0, LS1, VA, VB, VM). Four scalar instructions in one packet cost one packet time.
- Bit 14 of an instruction's opcode cell means "the packet continues". Some forms have that
  bit set, e.g. `M0.cmp{eq} aN,#imm,prX` and the `{..,concat}` vector stores. In `pack`
  layout the next instruction then joins their packet without warning. If both use the
  same unit, the result is undefined. Follow such forms with a `nop`, or use `line` layout.
- Multi-instruction `0x3Dxx` VLIW packet headers encode 32-byte fetch-line boundary
  crossings in bits 7..6 (for example `0x3D08` for `pc % 32 <= 24` vs `0x3D48` at `28..30`
  on 2-cell bodies, and `0x3D0A` for `pc % 32 <= 16`, `0x3D8A` at `18`, `0x3D4A` at
  `20..30` on 5-cell bodies). Aligning such packet blocks to a 32-byte boundary avoids
  crossings.

## 7. Power and I/O

- **Do not write CPM `0x250` bits 1..0 = 3** (a low-power mode) without a wake source that
  reaches the core. With interrupts disabled the core never came back until the next full
  restart.
- `SC.in{dw}` without `cpm` (the separate I/O space) stalled the core at I/O address 0.
- A read of radio-side registers on the bus while a data DMA was running stalled the core.
  Wait for a DMA with core-internal code only (the CPM `0x24` busy bit, or a delay loop),
  and do other bus accesses between DMAs.

## 8. Speed

- From the core's own program memory: about **0.8–0.87 G packets/s**, about one packet per
  cycle. A hardware loop costs nothing beyond the two packets after its end.
- From external memory (code fetched over the bus): fetch is the limit. About **38 ns per
  16-byte line** of 2-cell instructions, plus about **0.26 µs per loop pass**, roughly 8×
  slower. Copy hot code into program memory with the program DMA ([`core.md`](core.md)).

## 9. Vector-specific pitfalls

See [`vector.md`](vector.md) §5:

- A read too early from `VB.vadd32`/`vsub32`/`vshift` returns **0**, not the old value.
- `VB.vmovi` → `VB.vshift` needs 3 packets (old `vc` value on early read).
- `VB.vmova{1op}` → `VB.vfill` needs 2 packets (old `vc` value).
- A `vi` destination of an in-flight VB instruction reads as 0; keep reads of the old value
  strictly before the write.
- `VA.vmpyxp` with `vps0` = 6, 7 or 16 produces all-zero results.
- `sp` for wide vector stack spills/restores must point into local data memory
  (`0x00000`–`0x7FFFF`, e.g. `0x7EFFC`), not external memory.
