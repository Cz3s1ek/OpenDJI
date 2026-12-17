# Sparrow2 DSP vs Pigeon CEVA X164/XC4500 — image-family comparison (preliminary)

> **Historical comparison from 14 December 2026.** The header and padding
> observations below motivated the [15 December disassembly checks](../dsp/n3-live-verification.md).
> Those checks support CEVA-X for Sparrow2 and include a G2 X164 spot check.
> The container reports `0x73200000`. The older address below remains unresolved.

## TL;DR

The Sparrow2 `dsp_bllk.bin` image starts with the **same DSP image header**
`{format=1, 0x1000}` and the **same NOP/padding words** (`0x3ca03ca0`,
`0xf8000000`, `0x00009aa0`, `0x0000daa0`, `0x3ca0f800`, `0xf800000x`) as the
Pigeon **CEVA X1643 / XC4500** images. The Sparrow2 **ARM** BLLK images
(`ap`/`cp`/`l1c`) do **not** share that header or those words — they start with
the Cortex-M7 vector table and contain ARM opcodes. The header/padding is
therefore **DSP-image-specific**, not a generic BLLK container artefact.

Top-100 32-bit **code-word** overlap is low (X164 `0.042`, X450 `0.307`,
X451 `0.22`), so the code differs; the shared header/padding makes the **same
CEVA X/XC family** a strong hypothesis, not a proof. The decisive test is to
disassemble `dsp_bllk.bin` at `0x20730000` with the CEVA X/XC tools and compare
against `X164`/`X450`/`X451` at their load addresses.

## Images compared

| Image | Size | First 16 bytes | Top 5 32-bit words | Zero | Entropy |
|---|---:|---|---|---:|---:|
| Sparrow2 `dsp_bllk.bin` | 244,800 | `01 00 00 00 00 10 00 00 00…` | `0x00000000`, `0xf8000000`, `0x3ca03ca0`, `0x00009aa0`, `0x0000daa0` | 25.2 % | 6.35 bit/B |
| Pigeon `X164` (X1643) | 995,808 | `01 00 00 00 00 10 00 00 00…` | `0x00000000`, `0x3ca03ca0`, `0x17171717`, `0x0a0a0a0a`, `0x11420a7a` | 34.2 % | 5.69 bit/B |
| Pigeon `X450` (XC4500_0) | 827,584 | `01 00 00 00 00 10 00 00 00…` | `0x00000000`, `0x3ca03ca0`, `0xf8000000`, `0x00009aa0`, `0x3ca0f800` | 67.3 % | 3.23 bit/B |
| Pigeon `X451` (XC4500_1) | 477,344 | `01 00 00 00 00 10 00 00 00…` | `0x00000000`, `0xf8000000`, `0x3ca03ca0`, `0x00009aa0`, `0x3ca0f800` | 70.3 % | 3.02 bit/B |

Control — the Sparrow2 **ARM** images have a different start and no DSP header:

| Image | Size | First 16 bytes | Top 5 32-bit words |
|---|---:|---|---|
| `ap_bllk.bin` (M7) | 330,212 | `00 e5 06 20 dd 37 00 00 …` | `0x00000000`, `0x4f464e49`, `0x00044c9c`, `0xff01ff01`, `0x4f525245` |
| `cp_bllk.bin` (M7) | 431,892 | `00 83 06 20 d9 05 00 00 …` | `0x00000000`, `0x00002e67`, `0x41f0e92d` (push), `0x8ff0e8bd` (pop), `0x00004770` (bx lr) |
| `l1c_bllk.bin` (M7) | 322,636 | `78 bd 08 20 89 06 00 00 …` | `0x00000000`, `0x00003fab`, `0x00004770`, `0xf44f2001`, `0xb2c01c40` |

## Method / reproduce

- The Sparrow2 payload `dsp_bllk.bin` is archived separately.
- Pigeon chunks: extract from a Pigeon `cp.img` with the public o-gs key:
  ```sh
  python3 tools/pigeon/pigeon_unpack.py extract cp.img \
    --ogs-path /path/to/dji-firmware-tools --key-name TBIE-2020-02 \
    --out pigeon-cp
  # -> cp_X164.bin, cp_X450.bin, cp_X451.bin
  ```
  The `cp.img` chunk map is in
  [`pigeon-zv900-architecture.md`](pigeon-zv900-architecture.md) §4
  (`X164` @ `0x12804000`, `X450` @ `0x12a04000`, `X451` @ `0x12c04000`).
- Stats: 32-bit little-endian word histogram, zero fraction, byte entropy,
  top-100 word Jaccard.

## Variant metadata (all Sparrow2 `dsp.img` generations)

All six archived Sparrow2 `dsp.img` variants are `IM*H v2 auth=PRAK enc=TBIE`,
`dsp / TBLD`, one `BLLK` chunk, entry `0x20730000`, BLLK load `0x0073200000`:

| Variant | Container | BLLK | plain_cksum |
|---|---:|---:|---|
| `wa020` | 254,976 | 254,368 | `0x819a627b` |
| `wa520` | 359,616 | 359,008 | `0xa0bb90a7` |
| `wa521` | 359,616 | 359,008 | `0xa0bb90b3` |
| `wa530` | 255,648 | 255,040 | `0x5d2663fa` |
| `za530_lite` | 245,408 | 244,800 | `0xeb6d6606` |
| `za530_pro` | 245,408 | 244,800 | `0xeb6d6605` |

`za530_lite`/`za530_pro` are nearly identical (one-bit `plain_cksum` difference);
`wa520`/`wa521` are 359 KB (larger); `wa020`/`wa530` are ~255 KB. The
`dsp_bllk.bin` compared above is the `za530_lite` plaintext.

**Generation boundary:** the `wa*` images are the G3/older generation
(`wa530` = G3 1400, 255,648 B; `wa520`/`wa521` older, 359,008 B BLLK;
`wa020` 254,368 B), while `za530_lite`/`za530_pro` are the N3 generation. The
N3's LK only decrypts the `za` generation; see the live attempt below.

**Offline decryption is not possible with the public keys.** All six public o-gs
`TBIE` keys (`2021-08`, `2021-06`, `2020-04`, `2020-02`, `2019-11`, `2018-07`)
fail the `plain_cksum` on the Sparrow2 `TBLD` generation; the content key is
efuse/hardware-backed. The `dsp_bllk.bin` plaintext was obtained by staging the
stock image through the radio LK's fastboot (the die decrypts it in RAM with its
own key) and dumping the RAM — see
[`sparrow2-architecture.md`](sparrow2-architecture.md) item 4 and
[`../../sdr/sparrow2_lk_dump.py`](../../sdr/sparrow2_lk_dump.py).

To compare the **code** of the other variants, repeat that volatile path for each
`dsp.img` (`setprop dji.sdrs_agent_service 0` → `gpio0` pulse → BootROM
`2ca3:0040` → `brload bootarea.img` → LK `18d1:d00d` → `fastboot flash dsp
<variant>` → RAM dump → `setprop dji.sdrs_agent_service 1`). That is a die-side
operation, not offline.

### Live `wa520` attempt (N3, 2026-12-14)

The N3's LK staged `wa520/dsp.img` (`modem-sparrow-dsp`, `I:Verify success`)
and the first 128 KB at `0x73200000` was dumped. It is **ciphertext**:
entropy 8.00 bit/B, zero 0.004, no `{1,0x1000}` header, top words all ~0.0 %.
The N3's LK verifies the signature but its efuse key does not decrypt the
**`wa`** generation. `za530_lite`/`pro` (N3) are the only ones the N3 decrypts;
`dsp_bllk.bin` is the `za530_lite` plaintext. To compare the `wa`/G3 variants,
use a **G3 (ZV902)** LK with the matching generation, or the `wa` key (not
public).

The full 359 KB `wa520` dump also failed at random 4 KB chunks (49 %/69 %);
the 128 KB / 1 KB-chunk head succeeded. The tool could keep partial data and/or
use smaller chunks, but the ciphertext makes the full dump moot on the N3.

## Interpretation

- **Shared, DSP-specific:** the 8-byte header `{1,0x1000}` and the NOP/padding
  family `0x3ca0…` / `0xf800…` / `0x9aa0` / `0xdaa0`. The ARM images do not
  have them.
- **Not shared:** the bulk of the code words (Jaccard 0.042 for X164; the
  X450/X451 value is inflated by their high zero/padding fraction).
- **Conclusion:** the Sparrow2 DSP is very likely the **same CEVA X/XC image
  family** as Pigeon (same DSP boot header + NOP encoding), but a different
  build/generation; the low code overlap means the ISA cannot be confirmed from
  histograms alone.

## Decisive test (pending)

Load the image in the CEVA X/XC disassembler (TRACE32 or the CEVA toolchain):

| Image | Load address |
|---|---:|
| Sparrow2 `dsp_bllk.bin` | `0x20730000` |
| Pigeon `X164` | `0x12804000` |
| Pigeon `X450` | `0x12a04000` |
| Pigeon `X451` | `0x12c04000` |

If `dsp_bllk.bin` decodes into plausible CEVA X/XC instructions (prologues,
branch targets, the same opcode fields as `X164`/`X450`/`X451`), the Sparrow2
DSP is CEVA-family and the TRACE32 Ceva X tools are relevant. If it does not,
the Sparrow2 DSP is a different vendor core that merely shares the DSP image
header/padding.

## Caveats

- The `{1,0x1000}` header and the `0x3ca0`/`0xf800` words could be **DSP
  boot-image padding/NOP**, not an ISA fingerprint; the control (ARM BLLK
  images) shows they are at least DSP-specific.
- The Sparrow2 image is a **different generation** from Pigeon; a different
  code build is expected even for the same ISA.
- The repo's earlier label "custom VLIW-ish ISA / vendor DSP" in
  [`sparrow2-firmware-map.md`](sparrow2-firmware-map.md) §3.6/§9 remains the
  conservative description until the disassembler test is done.

## Related

- [`sparrow2-firmware-map.md`](sparrow2-firmware-map.md) §3.6, §9
- [`pigeon-zv900-architecture.md`](pigeon-zv900-architecture.md) §4 (CEVA X1643/XC4500)
- [`../../tools/pigeon/README.md`](../../tools/pigeon/README.md) (container extraction)
- [`custom-sdr-firmware-options.md`](custom-sdr-firmware-options.md)
