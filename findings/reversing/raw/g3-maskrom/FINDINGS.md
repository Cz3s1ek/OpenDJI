# G3 LK static analysis — mask-ROM / ROM-key path

Ghidra 12.2 headless, flat binary `g3-lk.bin` at base `0x61100000`,
`ARM:LE:32:v7` (Cortex-M7, Thumb-2). Project: `C:/Users/lenny/opendji/ghidra-proj`.

## Answers

### 1. `keymgr_get_rom*` / `se_get_image_root_enc_key` are efuse/OTP paths

`FUN_611006b4` (logs `se_get_image_root_enc_key`) and `FUN_61103730`
(logs `keymgr_get_rom_pubkeyhash` / `keymgr_get_romrrpk`) call the key
helpers:

- `FUN_6110ad42(buf, 0x20)` → loops 8× `FUN_61102c98(i, buf+i*4)`
- `FUN_6110ad08(buf, 0x10)` → loops `i=8..11` `FUN_61102c98(i, buf)`
- `FUN_6110acf4(&v)` → reads `*(uint32_t*)0x4804003c`, field `(v & 0x7ffff) >> 16`
- `FUN_6110b39c` → `FUN_6110b284`, walks LK RAM tables at `0x61116808` (stride
  `0x340`, 20 entries) and `0x61118208` (stride `0x40`, 8 entries)

`FUN_61102c98` → `FUN_61102e50`:

```c
int FUN_61102e50(uint index, undefined4 *out) {
  if (*0x61116674 == 0) {
    if (index > 0x3f || out == NULL) return -1;
    *(uint32_t*)0x48043008 = index;      // efuse/OTP group/index
    *(uint32_t*)0x48043004 |= 4;         // start/control
    if (FUN_61102cb8(0x48043004, 2, 2) == 0) {
      *out = *(uint32_t*)0x48043018;     // latched data
      return 0;
    }
  }
  return ...
}
```

So the "ROM key" is the **root key hash read from the efuse/OTP security
controller** (`0x48043004/08/18`), with the key-available status at
`0x4804003c`. It is **not** a read of the on-chip mask ROM code.

The decryption path uses the hardware AES engine at `0x11000000` /
`0x11001080` (`FUN_6110ac88`, `FUN_6110ab4c`, `FUN_6110abd8`, `FUN_6110186e`,
`FUN_61101908/18/94`). No fixed ROM-memory call or ROM API table appears.

### 2. `0x00200000` / `0x08000000` were a false lead

The literal scan found `0x08000000` at `0x61112168` and `0x00200000` at
`0x61112171`, but the bytes around `0x6111215c` are a **bitmask table**:

```
0x6111215c: 0x01000000
0x61112160: 0x02000000
0x61112164: 0x04000000
0x61112168: 0x08000000   <-- 1<<27, not a flash base
0x6111216c: 0x10000000
0x61112170: 0x20000000
0x61112174: 0x40000000
0x61112178: 0x80000000
```

`0x00200000` at `0x61112171` is a **misaligned overlap** of `0x20000000` at
`0x61112170`, not a real literal. Neither address is referenced by code.

### 3. No ROM read primitive in the LK

- `hexdump`/`dw`/`db` only read mapped memory; no ROM command.
- `boot_info` / `read context head` (`FUN_61103aa4`, `FUN_61103e8c`,
  `FUN_61103fd8`, `FUN_6110408c`) read boot context from eMMC/spiflash.
- `FUN_6110b248` (`mem addr ... invalid`) is an image-load range validator,
  not a ROM reader.
- `fastboot` (`FUN_611076fc`) is download/flash only.

### 4. Live software tests (already done)

- LK `hexdump 0x00200000` / `0x08000000` → hardfault.
- AP hook MPU R11 (1 MiB) at both, `CMD_READ_MEM` → `bulk IN rc=-108` (bus
  fault) with RO `0x12080027` and RW `0x13080027`.
- BootROM `2ca3:0040`: `enuflag` → `'D'`; candidate `R/r/M/m/X/x` commands
  (with/without address+length) → no response.

## Conclusion

The static path confirms the live result: the G3 LK has **no software path to
the on-chip mask ROM**. The `keymgr_get_rom*`/`se_*` functions are efuse/OTP +
hardware-AES key paths; the `0x00200000`/`0x08000000` candidates were a
bitmask-table artifact. The next track is SWD/JTAG (or a BootROM read primitive
found outside this firmware).

## Files

- `findings.txt` — all string/literal references + decompiled C
- `callees.txt` — decompiled key/AES/efuse callees
- `functions.csv` — function list
- `decompiled/` — per-function C
