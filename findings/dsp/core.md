# CEVA-X Core: Memories, DMA, Interrupts and Registers

Source: `docs/CORE.md` of the reference SDK. All items are third-party device observations;
[device] marks behaviour checked by a test program on the real core.

---

## 1. Memories

| Space | Range | Notes |
|---|---|---|
| Program memory | `0x00000`–`0x3FFFF` (byte addresses) | The core's instruction memory, filled by the program DMA. Stock firmware program ends near `0x290E0` in the source's build; above that unused. Code runs at ~one packet per cycle |
| Data memory | `0x00000`–`0x7FFFF` (512 KiB) | Loads, stores, vector loads/stores |
| External memory | 32-bit bus addresses | Reached through the data DMA, and usable as fetched code (much slower; see [`pitfalls.md`](pitfalls.md) §8) |

**Live-state hazard (source):** while the stock firmware state is live, data-memory words
`0x14`–`0x3C`, `0x0220`, `0x0228`, `0x0420`–`0x0428` and `0x0620` change by themselves —
avoid them for our own buffers.

## 2. Core registers (CPM space)

Written with `SC.out{dw,cpm} gN,(rM)` and read with `SC.in{dw,cpm} (rM),gN`, where `rM`
holds the register address. The short form `SC.in{dw,cpm} @offset` reads
`mod2 << 8 | offset`; set `mod2` back to 0 afterwards.

### 2.1 Program DMA (external memory → program memory)

| CPM | Meaning |
|---|---|
| `0x08` | source: external address |
| `0x0C` | destination: program-memory address |
| `0x10` | size in bytes. Writing it starts the copy; bit 29 reads 1 while busy |

To run code from program memory: copy it with the program DMA, wait until bit 29 of `0x10`
reads 0, then `SQ.call{t} ADDR` or `SQ.br{t} ADDR` into it.

### 2.2 Data DMA (external memory ↔ data memory)

| CPM | Meaning |
|---|---|
| `0x1C` | external address |
| `0x20` | internal address (data memory, `0`–`0x7FFFF`) |
| `0x24` | write: control \| size in bytes; the write starts the copy. Read: bit 29 = busy, low bits = bytes still to go |

Control values:

| Direction | Control bits |
|---|---|
| external → internal | `0x1C000000` |
| internal → external | `0x5C000000` (bit 30 set) |

Examples `examples/30_dma_in.s` and `31_dma_out.s` move 256 bytes each way [device].
The DMA runs in the background while the core computes.

Measured speeds [device]:

| Direction | Rate |
|---|---|
| external → data memory | ~2.3 GB/s |
| data memory → external | ~3.3 GB/s |

Wait-loop pattern used by stock firmware:

```asm
wait:
SC.in{dw,cpm} (r1),g1       // r1 = 0x24
nop
nop
nop
SC.tsts{bit} g1,#0x1D,prs0  // prs0 := busy (bit 29)
nop
nop
SQ.br{nt} wait,?prs0
nop
nop
```

### 2.3 Other core registers

Observed after a restart / meaning:

| CPM | Value / purpose |
|---|---|
| `0x04` | `0x00040000` |
| `0x18` | `0x00073FDF` |
| `0x28` | `1` |
| `0x30` | `0x0014A6B3` |
| `0x250` | `0x0001FFF1`; power mode in bits 1..0. **Do not write `3` without a working wake source** ([`pitfalls.md`](pitfalls.md) §7) |
| `0x304` / `0x308` / `0x30C` | profiler page: `0xFFFFFFFF` / `0` / `0`; FRCC and WAITCNT read 0, so no usable cycle counter |
| `0x1530` / `0x1540` / `0x1550` | region descriptors, `0x1FFFFFFF` |

Machine-readable copy: [`data/ceva-x-core-regs.csv`](data/ceva-x-core-regs.csv).

## 3. Interrupts

- **Vector table at program address 0.** The interrupt controller's IRQ enters at P `0x80`,
  and `SQ.trap3` enters at P `0x2C0`.
- **Masks:** `imask` = `modp` bits 8..13 (1 = enabled), `imaskt` = `modpb` bits 4..7,
  `ipendt` = `modpb` bits 0..3. Read them with `SC.mov modp,rN` / `SC.mov modpb,rN`.
  - Enable: `SQ.set #0x3F,imask` then `SQ.eint`.
  - Disable: `SQ.dint`.
  - Clear pending traps: `SQ.rst #0x0F,ipendt`.
  - A trap with the global enable off goes pending.
- **Interrupt controller:** ARM GIC-400 at bus address `0x50080000` (distributor
  `0x50081000`, CPU interface `0x50082000`), 288 IDs, one CPU interface. The DSP's accesses
  to it are secure. A full restart of the core resets it, so code that wants interrupts
  sets it up itself.
- **Worked example, SPI `0x83` [device: took at P `0x80`]:**
  - IGROUPR4 bit 3 (group 1)
  - priority `0x20`
  - ISENABLER4 bit 3
  - GICD_CTLR = `2`
  - GICC PMR = `0xFF`
  - BPR = ABPR = `2`
  - GICC_CTLR = `6`
- Handler stores land, and `a0` is not banked: save whatever a handler uses.
- **Open questions (source):** the single `imask` bit for each source, a handler that
  returns with `SQ.reti`, and waking from the power mode.

## 4. How the live N3 image uses this

In the live N3 `0900` `BLLK` image the vector table at logical `0x20`…`0x2E0` consists of
`SQ.brr` stubs. The IRQ entry at `0x80` jumps to `0x608`, matching the documented IRQ P
`0x80` address. The `0x2C0` slot in this build is zero-filled and `0x2E0` is a self-branch
(`SQ.brr{t} 0x2E0`), so the `SQ.trap3` entry is not present as a handler in the N3 `0900`
image (verify per build). See [`n3-live-verification.md`](n3-live-verification.md).
