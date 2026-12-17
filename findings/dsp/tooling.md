# CEVA-X Assembler, Disassembler and Simulator

Source: `docs/ASSEMBLER.md`, `cevasm.py`, `cevadis.py`, `cevax/` of the reference SDK.
The tools are standard-library Python 3.8+; the reference tree is the runnable copy (AGPL).
This page records the syntax, layout rules, coverage and limitations so OpenDJI can use the
formats without importing the code.

---

## 1. Source syntax

```text
// a comment (also ';;' starts one)
label:                       // a label on its own line
SC.mov #0x40,r5              // one instruction per line; '#' starts an immediate
S.mov #0x1B,modg ; nop       // ';' separates instructions on one line
.align                       // pack layout: start a new 16-byte line
.cells 3CA0 3CA0             // raw cells in execution order
.mem 3CA0 3CA0               // raw cells in memory order (as a memory dump shows them)
nop                          // 3CA0
halt                         // 3007: branch to itself
```

- Immediates are decimal or `0x` hex. Negative shift counts can be written `#-3` or
  `#0xFFFFFFFD`.
- Branch/call/loop targets are labels or absolute addresses.

## 2. Layouts

| Layout | Behaviour |
|---|---|
| `line` (default) | One instruction per 16-byte line. It runs last in its line, after NOPs, so every instruction is followed by at least four NOP packets. Slow but safe: hides most latencies and the hardware-loop tail rule |
| `pack` | Instructions back to back in execution order. An instruction never straddles a line; the rest of a line is filled with NOPs. You schedule the NOPs yourself |
| `.align` | Forces a new 16-byte line in `pack` layout |
| `--base ADDR` | Program-memory address of the image's first byte. Absolute branches/calls use it; assemble for the address the code will run from |

## 3. CLI tools

```text
python cevasm.py SOURCE.s [-o OUT.bin] [--hex] [--list]
                           [--layout line|pack] [--base ADDR] [--allow-loop-tail]
python cevasm.py -e "INSTR; INSTR; ..." [options]
python cevadis.py IMAGE.bin [--base ADDR] [--start OFF] [--length N] [--all]
python cevadis.py --hex "CELL CELL ..."              # cells in memory order
```

- Image format: 16-bit little-endian cells in memory order from offset 0, padded to whole
  lines.
- `cevasm.py` exits with an error if a hardware loop breaks the tail rule unless
  `--allow-loop-tail`.
- `cevadis.py` hides NOP-only rows unless `--all`. Addresses are execution-order (logical)
  addresses — the ones branches use.
- `--start` must be a multiple of 16 (whole lines).

Example listing format:

```text
00000008  F800 0000 B3B4 0805  SC.mov #0x40,r5
00000018  F800 0000 8DEC 1100  S.mov #0x0,a1
0000004E  3CA0                 nop
0000006C  9E80 089F            SQ.mov a2,lci0
```

## 4. Encoder coverage

**Formula-based forms (every operand value):**

- `SC.mov #imm32,REG` / `SC.mov{12} #imm12,REG` (r, g, s, mod, modu, sp);
  `SC.mov aN,sp`; `S.mov[{u}] #imm32,aN`; `S.mov #imm16,modg`;
  `S.cmp{eq} aN,#0x0,prP`.
- `SQ.mov aN,lci0`, `SQ.bkrep lci0,LABEL`, `SQ.br{t|nt[,dsN]} ADDR[,?PRED]`,
  `SQ.call{t[,dsN]} ADDR`, `SQ.brr`/`SQ.callr` (2-cell short and 4-cell signed `{..,ext}`
  PC-relative), optional leading `|| ` for the VLIW parallel bit `0x4000` on extended forms.
- Predicated stores `LS0.st{dw} aY,(rN)[+],?PRED`; `M0.mpy[{su|us|uu}]`.
- `VB.vadd16/vsub16/vadd32/vsub32/vxor/vand{8op}` and `VB.vshift{8op,ar|lg}` on any
  vi/vo registers; `VB.vlbf #imm,vps0|vmsn0|vsatmod|vrndx|vrndv`.

**Instruction forms with operand fields (`data/ceva-x-forms.csv`):**

```text
LS0.ld{dw} (r),a   (r)+,a          LS0.ld{dw,u} (r),a   (r)+,a
LS0.st{dw} a|r|g,(r)   a|r|g,(r)+
M0.add / M0.sub  a,a,a   a,#imm,a  M1.add / M1.sub  a,a,a
M0.mac  aNl|h,aNl|h,a              M0.mpy{2b}  aNl|h,aNl|h,a
M0.abs{dw} a,a    M0.neg a,a       S.and / S.or / S.xor  a,a
S.shift{dw,ar|lg} a,#imm,a         SC.adds r,#imm,r
SC.cmpzs{eq|neq} r,PRED            SC.mov a,r|g   r|g,r|g   S.mov a,a
LS0.vlddw{8dw} (r)|(r)+|(r)+s0,vi  (r)+s0,vo     LS1.vlddw{8dw} (r)|(r)+s0,vi
LS0.vstdw{8dw} vi,(r)|(r)+s0       vo,(r)+s0
VB.vfill{8op,dw} vc,vi             VB.vmovi #imm,vc
VA.vmpyxp{8op,conj} vi,vi,vi
```

**Exact encodings that ran on hardware (`data/ceva-x-fixed-encodings.csv`, 85 entries):**
core-register access (`SC.in/out{dw,cpm}`, `SC.tsts{bit}`, `SC.mov modp|modpb,rN`),
interrupt control (`SQ.dint`, `SQ.eint`, `SQ.set #0x3F,imask`, `SQ.rst #0x0F,ipendt`),
`SQ.ret`, `LS0.push lr`, `LS0.pop lr`, `SQ.modlci lci0<<1+1`, `SC.lbf` (vux, stride0,
stride1), `VB.vmova` forms, `VA.vmpy` forms and `LS0.vstdw{8dw,concat}`.

**Anything else:** `.cells` / `.mem`. The disassembler decodes all of the above and prints
`.cells XXXX` for unknown cells.

## 5. Python API (reference tree)

```python
import cevax
cevax.encode(text, pc=0, labels=None)     # -> [cells], execution order; raises EncodeError
cevax.decode(cells, i=0, pc=0)            # -> (text, ncells) at cells[i]
prog = cevax.assemble(src, layout="line", base=0)
prog.mem          # {memory byte offset: cell}
prog.listing      # [(logical offset, cells, text)]
prog.labels       # {name: logical offset}
prog.loop_problems
cevax.image(prog)                         # memory-order cells
cevax.disassemble(cells, base=0, show_nops=False)   # -> [(address, cells, text)]
cevax.lmap(addr)                          # memory <-> execution-order address in a line
```

- `assemble` also accepts `layout="pack"` and `pad`.
- The disassembler handles `F8xx` 4-cell instructions, 2-cell extensions, vector forms and
  unknown cells. `disassemble` takes memory-order cells whose first cell is at `base`
  (16-byte aligned) and emits logical addresses.

## 6. Simulator (`cevax/sim.py`)

`X(mem).run(lines, layout="line"|"pack")` runs single-issue scalar code with layout timing
(`pack`: one source line = one packet; `line`: each instruction after its line's NOPs).

Supported:

- 32-bit semantics, labels, `SQ.bkrep` loops, absolute branches `SQ.br{nt|t} LABEL[,?PRED]`.
- Every register read checked against the safe latencies in [`pitfalls.md`](pitfalls.md) §4;
  an early read raises `XErr` instead of silently using the old value. The safe distances
  flag some device-proven tight code (`13_loop_width.s`).
- Loop rules are checked too.
- Covers common scalar instructions (moves, add/sub, mac/mpy, shifts, logic, compares,
  loads/stores) and the 64-byte vector load/store. Other instructions raise
  `XErr("not simulated: ...")`.
- Memory is a dict of 32-bit words by byte address; unset words read as `0x5A5A5A5A`.

Example:

```python
from cevax.sim import X
src = open("examples/10_sum.s").read().splitlines()
mem = {0x63100 + 4 * i: i + 1 for i in range(8)}
x = X(mem).run(src, layout="line")
print([hex(mem[0x40 + 4 * i]) for i in range(8)], x.packets)
```

The SDK's `tests/test_sdk.py` checks: every example assembles, disassembles back to its own
text and reassembles to the same image; formula sweeps round-trip; the simulator runs the
10 scalar examples it covers and gets their expected words. We ran this test suite on
2026-12-15: `simulated 10 examples / OK`.

## 7. Self-test coverage and gaps

Source-stated status:

- Encoder covers schema scalar instructions, main vector loads/stores/ALU and exact vector
  encodings that ran on hardware.
- Disassembler prints `.cells XXXX` for unknowns.
- **Getting code onto the DSP is outside the scope of the SDK.** You need your own way to
  load program memory and start the core.
- Results in docs are tagged [device] or [encoding]; unmarked text is "best reading of the
  evidence".

See [`n3-live-verification.md`](n3-live-verification.md) for how much of the live N3 image
this decoder resolves today (it deliberately prints `.cells` for unknown encodings and
data-table regions).
