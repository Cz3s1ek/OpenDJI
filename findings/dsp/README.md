# Sparrow2 CEVA-X DSP — ISA, Tooling and Live Image

The DSP inside DJI's S2 radio chip (`dsp` / `BLLK` image) is a **CEVA-X family VLIW DSP**.
This category records its instruction set, vector units, memory/DMA/interrupts, pitfalls,
assembler/disassembler/simulator behaviour, and the live N3 image checks.

Source: `E420Z/Dji-N3-ceva-x-dsp-sdk-asm-dsm` (2026-12-15, AGPL-3.0). The author states
the core, memory map and CPM DMA interface are present on N3 and verified on G3.
Our own verification: live N3 `01.00.0900` `dsp.img` pull and decrypted `BLLK` checksum,
plus offline disassembly of the live N3 and G3 `dsp` images.

Status key: ✅ live-verified on our hardware · ⚠️ third-party / static / partial · ❌ disproven.

---

## Documents

| Document | Summary | Status |
|---|---|---|
| [`core.md`](core.md) | Memories, program/data DMA (CPM registers, speeds, wait loop), core registers, power/IO traps, interrupts and GIC-400 vector table | ⚠️ third-party device |
| [`isa.md`](isa.md) | Execution model (16-bit cells, line reversal, packets, units, registers), instruction reference with encodings/effects, fixed system encodings, unknown areas | ⚠️ device + encoding |
| [`pitfalls.md`](pitfalls.md) | Store saturation, hidden predicates, no-interlock latency table, hardware-loop rules, packet boundary traps, power/IO and speed | ⚠️ device |
| [`vector.md`](vector.md) | Two vector units (`vi`/`vo`), setup prologue, loads/stores/arithmetic/complex multiply, `vps0` shift table, vector latencies | ⚠️ device |
| [`tooling.md`](tooling.md) | Source syntax, line/pack layouts, CLI, encoder coverage, Python API, simulator semantics and coverage | ⚠️ third-party |
| [`examples.md`](examples.md) | All 35 device-verified example programs, grouped by property, with their checks | ⚠️ device |
| [`n3-live-verification.md`](n3-live-verification.md) | Our live N3 `dsp.img` pull, container/plaintext hashes, N3↔G3 image comparison, disassembly coverage and what was not executed | ✅ live (read-only) |

Data tables:

| File | Contents |
|---|---|
| [`data/ceva-x-instructions.csv`](data/ceva-x-instructions.csv) | Condensed instruction reference: syntax, cells, encoding formula, effect, evidence |
| [`data/ceva-x-forms.csv`](data/ceva-x-forms.csv) | Every encoder form/variant with bit fields, cells, predicates and signed/same rules |
| [`data/ceva-x-fixed-encodings.csv`](data/ceva-x-fixed-encodings.csv) | All 85 exact one-off encodings verified on device |
| [`data/ceva-x-latencies.csv`](data/ceva-x-latencies.csv) | Scalar and vector producer→consumer distances and early-read values |
| [`data/ceva-x-vps0.csv`](data/ceva-x-vps0.csv) | `vps0` → `VA.vmpyxp` right-shift table (0..16) |
| [`data/ceva-x-core-regs.csv`](data/ceva-x-core-regs.csv) | CPM core registers, reset values, busy bits and DMA controls |
| [`data/ceva-x-examples.csv`](data/ceva-x-examples.csv) | The 35 example files with area, layout, property and headline result |

---

## Core identity

| Item | Value |
|---|---|
| CPU | CEVA-X family VLIW DSP (scalar + two vector units) |
| Version register | `SC.mov version,rN` reads `0x4500131F` |
| Location | S2 radio chip, DSP image `dsp` / `BLLK` |
| Image container | `IM*H` v2, `PRAK` auth, `TBIE` encryption, one `BLLK` chunk |
| Program memory | `0x00000`–`0x3FFFF` byte addresses; data memory `0x00000`–`0x7FFFF` (512 KiB) |
| External bus | reached via data DMA, not directly |
| DMA | program DMA (`cpm 0x08/0x0C/0x10`) and data DMA (`cpm 0x1C/0x20/0x24`) |
| Interrupts | vector table at P 0, IRQ at P `0x80`, `SQ.trap3` at P `0x2C0`; GIC-400 at `0x50080000` |

The stock firmware program ends near `0x290E0` in the source's G3-generation build; the
space above is unused there (source claim; our disassembly of the live N3 `0900` image
shows code/constants across the whole `0x3BC40` payload, see
[`n3-live-verification.md`](n3-live-verification.md)).

## Relation to existing OpenDJI findings

- [`../sdr/sparrow2-firmware-map.md`](../sdr/sparrow2-firmware-map.md) §3.6 previously
  described the DSP as "custom VLIW-ish ISA (ISA not yet identified)". This category
  identifies it as CEVA-X and supplies the instruction set and tooling reference.
- [`../sdr/sparrow2-architecture.md`](../sdr/sparrow2-architecture.md) and
  [`../root-and-security/crypto-and-containers.md`](../root-and-security/crypto-and-containers.md)
  cover the `IM*H` `PRAK`/`TBIE` container; the live N3 `dsp.img` pull in
  [`n3-live-verification.md`](n3-live-verification.md) matches that format.
- [`../sdr/pigeon-zv900-architecture.md`](../sdr/pigeon-zv900-architecture.md) documents
  the G2 Pigeon DSP images `X164`/`X450`/`X451`. Our offline check shows the Pigeon `X164`
  image decodes with the same ISA vocabulary and the same reset-stub style (see the
  verification page); the G2 loader/memory map is different and was not tested live.
- [`../firmware/zv900-ghidra-pass.md`](../firmware/zv900-ghidra-pass.md) records that
  Ghidra has no processor for the DSP images. This ISA reference gives the encoding layer
  needed to build one.

## What is and is not available

**Available from this knowledge:**

- Decode/encode instructions from raw 16-bit cells in execution or memory order.
- Understand the scalar/systolic pipeline latencies, hardware loops, packet rules and
  vector arithmetic well enough to read stock DSP code and write candidate routines.
- Parse and verify the live N3 `dsp.img` container, chunk checksum and plaintext payload.

**Not available yet:**

- A loader path to put code into the DSP and start it. The SDK states this is out of scope,
  and our existing finding says the internal DSP is inside a boot-verified `TBIE`
  container with no path to run our own code ([`../FINDINGS_LOG.md`](../FINDINGS_LOG.md)).
- Complete coverage of every opcode; unknown cells print as `.cells XXXX`. See
  [`tooling.md`](tooling.md) for the exact encoder coverage.

## Reference tree and licence

[Upstream SDK by E420Z](https://github.com/E420Z/Dji-N3-ceva-x-dsp-sdk-asm-dsm).
The tree is **AGPL-3.0**. OpenDJI is MIT; do not copy the reference Python into this tree.
The facts, encodings and tables in this category are documentation extracted independently;
the reference tree remains the runnable assembler/disassembler/simulator.

Quick commands in the reference tree:

```sh
python cevasm.py examples/10_sum.s --list
python cevasm.py examples/10_sum.s -o /tmp/sum.bin
python cevadis.py /tmp/sum.bin
python tests/test_sdk.py
```
