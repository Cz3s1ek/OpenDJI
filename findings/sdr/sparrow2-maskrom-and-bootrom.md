# Sparrow2: mask ROM, BootROM and what is actually reachable

Scope: the S2 ("Sparrow2") SDR die used in the Goggles 3 (`zv902`) and Goggles N3
(`zv300`). This note records which memory can be read without desoldering, what the
firmware says about the on-chip mask ROM, and the tests that were run on hardware.

Short version: **the AP's DRAM is readable; the on-chip mask ROM is not reachable in
software on either unit.**

Scope: the Ghidra analysis was run on the **G3** LK (`g3-lk.bin`); the N3 LK was then
compared against it byte for byte (see *N3 parity* below) rather than analysed
separately. The live memory-probe tests were run on a **G3**; the AP DRAM read was
verified on an **N3**. The BootROM USB interface only accepts firmware downloads,
and the LK build has no ROM read primitive.

## Address map (G3 `zv902`, fw 01.00.1400 / N3 `zv300`, fw 01.00.0900)

| Image | Load address | Core |
|---|---|---|
| LK (`BLLK`) | `0x61100000` | Cortex-M7, Thumb-2 |
| AP (`SDRAP`, FreeRTOS) | `0x00000400` | Cortex-M7 |
| CP (`BLLK` + `CP2` at `0x73078000`) | `0x70000000` | Cortex-M7 |
| L1C (`BLLK` + `L1C2` at `0x73018000`) | `0x71000000` | Cortex-M7 |
| SCP (`BLM0`) | `0x5FFEC000` | Cortex-M0 |
| DSP | `0x20730000` | vendor DSP ISA |

LK vector table: `SP = 0x61116440`, `reset = 0x61100de1`. AP: `SP = 0x2006e500`,
`reset = 0x00003889`. CP: `SP = 0x2006de50`. L1C: `SP = 0x2008fa48`.

The CP, L1C and SCP vector tables point at `0x545`, `0x689` and `0xe9` — inside the
image only if the link base is `0x0`. Disassembly at CP `0x544`:

```
544: b673        push {r0,r1,r4,r5,r6}
546: f04f 0000   mov.w r0, #0
54a: 6801        ldr r1, [r0]        ; reads the vector table at 0x0
54c: f381 8808   msr basepri, #0x88
550: 4811        ldr r0, [pc, #0x44]
552: 4780        blx r0
```

So those three images are linked against `0x0` and copied to the addresses above at
runtime. `0x0` in the CP/L1C/SCP address space is therefore the most likely mask ROM
window — but it is a different bus view than the AP's, and not reachable from the LK
console.

## The `keymgr_get_rom*` functions are efuse/OTP, not ROM code

Static analysis of `g3-lk.bin` (Ghidra 12.2 headless, base `0x61100000`,
`ARM:LE:32:v7`) shows the "ROM key" helpers read the security controller:

```
FUN_61102e50(index, out):
    if (*0x61116674 == 0) {
        if (index > 0x3f || out == NULL) return -1;
        *(uint32_t *)0x48043008 = index;   // efuse/OTP group
        *(uint32_t *)0x48043004 |= 4;      // start
        if (FUN_61102cb8(0x48043004, 2, 2) == 0) {
            *out = *(uint32_t *)0x48043018;  // latched data
            return 0;
        }
    }
```

- `FUN_611006b4` (logs `se_get_image_root_enc_key`) → `FUN_6110ad42(buf, 0x20)` → 8×
  `FUN_61102c98(i, buf+i*4)`
- `FUN_61103730` (logs `keymgr_get_rom_pubkeyhash` / `keymgr_get_romrrpk`) →
  `FUN_6110ad08(buf, 0x10)` → `i = 8..11`
- `FUN_6110acf4(&v)` reads `*(uint32_t *)0x4804003c`, field `(v & 0x7ffff) >> 16` (key status)
- Decryption uses the hardware AES engine at `0x11000000` / `0x11001080`
  (`FUN_6110ac88`, `FUN_6110ab4c`, `FUN_6110abd8`, `FUN_6110186e`, `FUN_61101908/18/94`)

No ROM API table and no fixed ROM entry point appear anywhere in LK.

## `0x00200000` and `0x08000000` were a false lead

Both come from a bitmask table, not from code:

```
0x6111215c: 0x01000000
0x61112160: 0x02000000
0x61112164: 0x04000000
0x61112168: 0x08000000   <- 1<<27
0x6111216c: 0x10000000
0x61112170: 0x20000000
0x61112174: 0x40000000
0x61112178: 0x80000000
```

`0x00200000` at `0x61112171` is a misaligned overlap of `0x20000000` at `0x61112170`.

## What was tried on hardware

All read-only; nothing was written to a partition, `/system` or `/vendor`.

| Test | Result |
|---|---|
| LK console `hexdump 0x1ff00000` | hard fault, console dies (unmapped) |
| LK console `hexdump 0x00200000` / `0x08000000` | hard fault, console dies |
| AP hook `CMD_W32` mapping 1 MiB MPU region at both addresses, `CMD_READ_MEM` | `bulk IN rc = -108`, RASR `0x12080027` (RO) and `0x13080027` (RW, TEX=1) |
| BootROM `2ca3:0040`, `enuflag` (`60 52 2a 7c`) → `'D'` | acknowledged |
| BootROM candidate read commands `R r M m X x`, with and without address+length | no response |

`brload` and `die_probe` implement the download handshake only: `enuflag` → `'D'` →
header → `'J'` → image → `'I'`. There is no read opcode to repurpose.

LK console commands present: `dw dh db mw mh mb fw fh fb mc run_test crash stackstomp
mtests chain sleep sleepm hexdump hexdump8_ex`. None of them reaches ROM.

## What is readable

The AP's DRAM is a plain `/dev/mem` read on a root shell. On the N3 the kernel exposes
a single region:

```
00000000-3b9fffff : System RAM        (954 MiB)
```

`dd if=/dev/mem bs=1M iflag=skip_bytes,count_bytes skip=<off> count=<len>` returns real
data (`count=1` → md5 `717243246011906980020486a7ab4185`). `/proc/kcore` does not exist
on these builds, so `/dev/mem` is the only path.

The AP is reachable over the die's RNDIS interface: the goggles configure
`192.168.60.2` on `rndis0`, and a root shell can be opened through the blackbox
service. On the N3 (fw 0900/1000) the blackbox client string is passed unfiltered to a
shell, so a listener can be started on `:4444`. On the G3 (fw 1400) the same field is
filtered — `;`, `|`, backtick, `$(` and `&` are rejected with `d6` — so that path does
not work there.

## What remains

- Mask ROM needs SWD/JTAG, or a read primitive inside the CP/L1C/SCP bus views (their
  ROM window is probably `0x0`, per the vector tables above).
- The AP DRAM dump is obtainable now on the N3 and is the only software-only capture
  available on either unit.

## N3 parity

`n3-lk.bin` and `g3-lk.bin` are the same build lineage: identical vector table
(`SP = 0x61116440`, `reset = 0x61100de1`), 1254 differing bytes out of 87 088 (1.4 %),
and the G3 image is 144 bytes longer at the tail. The regions that carry the
conclusion are **byte-identical**:

| Region | Size | Differing bytes |
|---|---|---|
| efuse helpers `0x2d00-0x2f00` | 512 | 0 |
| AES helpers `0xab00-0xb100` | 1536 | 0 |
| key status `0xad00-0xad40` | 64 | 0 |

So the efuse/OTP and hardware-AES finding holds for the N3 LK by byte equality, not by
assumption. The live hard-fault tests were not repeated on the N3; what was verified
there is that `/dev/mem` reads AP DRAM.

## Raw analysis output

The Ghidra run behind the static section is published verbatim in
[`../reversing/raw/g3-maskrom/`](../reversing/raw/g3-maskrom/): the function list,
the string/literal dump with its surrounding C, the decompiled key/AES/efuse
callees, and one file per decompiled function.

## Reproduction

```bash
# static
ghidra_headless ghidra-proj g3-lk -import g3-lk.bin -processor ARM:LE:32:v7 \
    -loader BinaryLoader -loader-baseAddr 0x61100000
# live, AP DRAM (root shell required)
dd if=/dev/mem bs=1M iflag=skip_bytes,count_bytes skip=0 count=1 2>/dev/null | md5sum
```
