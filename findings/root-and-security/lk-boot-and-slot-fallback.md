# AP LK Boot Chain & A/B Slot Fallback Semantics (Goggles N3 / ZV300, E3T)

[Jump to boot chain overview](#boot-chain-overview)

**Confirmed (static analysis of `boot0.bin`/`boot1.bin` dumps 2026-12-05, fw-1000 OTA payload, decompiled `dji_update_engine`/`mmc_utils`/`libunrd`/`dji_sys`, live `env` dumps, fw-0112…fw-1000 + G3-1400 function index):**
The two 4 MiB eMMC hardware boot partitions (`mmcblk0boot0`/`boot1`) are the **bootloader A/B slots**. boot0 currently holds the fw-1000-generation LK (bit-exact to the OTA's `bootarea.img`), boot1 holds the previous fw-0900-era LK. Slot state, boot-failure counters and even the **LK's own console logs** live in the dual-copy `UNR0` env partition; the hardware partition actually booted is selected by `EXT_CSD[179]`, written by `dji_update_engine` (`setEnBootPartition @ 0x21e640`) and `mmc_utils bootpart enable`. The LK binary itself is stored **doubly encrypted** (outer `TBIE` package layer + inner efuse-keyed layer) and is not readable from these artifacts — LK-internal behavior is reconstructed from the shared DJI LK framework (radio-die LK recovered in plaintext) and marked accordingly.

Sources abbreviated:
`UE` = `artifacts/fw-1000/decomp/dji_update_engine.c` (Ghidra base 0x100000; line numbers = file lines; `@addr` = ELF vaddr−0x100000 as listed in `findings/reversing/index/fw-1000.csv.gz`),
`MMC` = `artifacts/zv300-0900/decomp-rest/mmc_utils.c`,
`SCR` = `artifacts/fw-1000/root/bin/*.sh`,
`OTA` = `artifacts/fw-1000/ota/`,
`LIVE` = `artifacts/blockpart-2026-12-05/envA.img`/`envB.img` (read-only dumps taken 2026-12-05),
`S2LK` = `artifacts/sparrow2-plaintext/lk_bllk.bin` (radio-die LK, plaintext — cross-evidence only).

---

## 1. `boot0.bin` / `boot1.bin` — container format, hashes, diff

### 1.1 Hashes and equality

| File | SHA-256 |
|---|---|
| `boot0.bin` (4 MiB) | `664fdc90a04ea1bfcebdf77caa0f97131234d1f037d381afabbeec149cfb15dd` |
| `boot1.bin` (4 MiB) | `435cc087c4d8b28cc05ead27aba5f06aa8ea7fd02074383107c8213ac908b7ee` |
| `OTA/bootarea.img` (1,127,904 B) | `14c2609cc56a15a30cc9a2d8b74b0e864a4ba6dacb0a6414480b118044537bc3` |

- **boot0 and boot1 are NOT identical**: 556,447 bytes differ (`cmp -l`). `bootarea.img` from the fw-1000 OTA is **bit-exact to boot0.bin[0:0x1135E0]** (0 differing bytes; the rest of boot0 is zero padding) — so boot0 = the last OTA-flashed bootarea, boot1 = the previous generation.
- Generation identification is carried **in the plaintext header**: `date` field of the `bootloader` image = `0x20260609` in boot0 vs `0x20260325` in boot1 (BCD `YYYYMMDD` u32 at file offset 0x468). These equal `ro.build.date` of **fw-1000** ("Tue Jun 9 03:30:37 CST 2026", `root/build.prop:9`) and **fw-0900** ("Wed Mar 25 12:14:08 CST 2026", `artifacts/zv300-0900/root/build.prop:2-4`). So: **boot0 = fw-1000 LK, boot1 = fw-0900 LK** — the two hardware boot partitions really are two LK generations used as A/B.

### 1.2 Physical layout of one 4 MiB boot partition (boot0 offsets verified)

| Offset | Size | Content | boot0 vs boot1 |
|---|---|---|---|
| `0x000000` | 0x30A | 864 B header blob: custom `0x60` header + 701 B body + `01 00 01 00` + 16 B trailer | **identical** (both partitions) |
| `0x000400` | 0x100 | `IM*H` v2 (pkg_format **2018**) main header of image #1, name **`bootloader`** | header fields identical; `scram_key` (0x430), `encr_cksum` (0x46C), payload digest (0x4A0) **differ** |
| `0x000460` | 4 | `IM*H` `type` field = **`TBLD`** (+ version=0 @0x464, date @0x468, `encr_cksum` @0x46C) | date/cksum **differ** |
| `0x0004C0` | 0x20 | chunk header 1: id=`BLLK`, offset=0, size=0x348F8, attrib=0, address=**0xFFFB0000** | identical |
| `0x0004E0` | 0x20 | chunk header 2: id=`BLFA`, offset=0x34900, size=0x80, attrib=0, address=**0xFFFEA000** | identical |
| `0x000500` | 0x180 | RSA-3072 signature over the header (`signature_size`=0x180) | identical |
| `0x000680` | 0x34980 | encrypted payload (BLLK = LK body 0x348F8 B, then BLFA 0x80 B) | **differs** (214,977 bytes) |
| `0x038000` | 0x320 | `PL*I` partition table (plaintext, see §1.4) | **identical** |
| `0x0390C0` | 0x1C0 | `BDIF` block (header `BDIF`,0x18,0x200000 + 416 B data) | **differs** (415 B) |
| `0x0C0000` | 0xE0 | `IM*H` v2 header of image #2, name **`M7firmware`**, date 0x20250812, chunk `M7FW` size 0x53377, load address **0xF2600000** (`header_size`=0xE0, one chunk) | headers identical, scram/digest **differ** |
| `0x0C00E0` | 0x180 | RSA-3072 signature of image #2 | **differs** |
| `0x0C0260` | 0x53380 | encrypted M7 firmware payload (ends exactly at 0x1135E0 = `bootarea.img` length) | **differs** (340,889 B) |
| `0x1139C0` | ~2.9 MiB | zeros | identical |
| `0x3FFE00` | 0x200 | last sector: boot0 contains ASCII **`im`** (2 bytes at 0x3FFE00); boot1 is all zero | **differs** |

`file(1)` classifies the embedded images as *"DJI firmware update (auth PRAK, enc TBIE)"* — matching the `IM*H` fields `auth_key="PRAK"`, `enc_key="TBIE"`, `auth_alg=262147` (0x40003). Field layout verified against `reference/repos/dji-firmware-tools/dji_imah_fwsig.py` `ImgPkgHeader` (header_version 2 = pkg_format 2018, `reference/.../dji_imah_fwsig.py:511-545`).

So **each boot partition carries two signed+encrypted images: the AP bootloader (LK) and "M7firmware"** (the coprocessor/FC firmware — cf. `fc_fw` in the PL*I table and `fc_tcm_dump.sh` which pulls `DTCM`/`ITCM_DTCM` FC crash dumps out of env, `SCR/fc_tcm_dump.sh`), plus a `PL*I` map and a `BDIF` block.

### 1.3 Encryption state of the LK body (what is and isn't readable)

- Outer package layer: per-image 16-byte `scram_key` stored RSA-wrapped after `PRAKTBIE` (offsets 0x430–0x43F; different in boot0/boot1). With the published community key **TBIE-2021-08** (first used 2021-08-28 on WM260; `dji_imah_fwsig.py:114-117`) the stored scram key decrypts (AES-ECB) to `36 13 BD E4 9E EC 10 B8 5C D0 2B 2C 01 71 D0 42` for boot0 — exactly the value `reference/repos/dji-firmware-tools/bootarea_goggles_head.ini` records. AES-CTR with that key over the payload (offset 0x680, single continuous counter across the BLLK+BLFA chunks, as `dji_imah_fwsig.py:1163-1170` implements for v2) yields output with entropy 7.988–7.990 bits/byte — **still random**. 9 further AES mode/key variants (CBC/ECB/CFB/OFB, key=scram or raw TBIE) also produce no structure. This reproduces and extends the earlier result ("68 offline AES-ECB/CBC combinations across 14 published keys yielded 0 structure hits", `findings/root-and-security/crypto-and-containers.md` §1): the E3T bootarea uses the TBIE *container format* but an **inner layer keyed by SoC-fused material** — the radio-die LK shows this layer exists as a separate keymgr/efuse stage (`S2LK` strings: `derive key failed`, `IMAGE ENC KEY V2`, `efuse verify failed`, `keymgr_get_rom_pubkeyhash`).
- **Consequence:** the LK body, the kernel in `normal.img` (also entropy ≈8.0, encrypted, written to `normal_2` by the OTA) and the `M7firmware` body cannot be string-inventoried from the archived artifacts. The LK string inventory below is therefore **container-layer only**, plus framework cross-evidence from the plaintext radio LK (same DJI BLLK framework).

### 1.4 Plaintext string inventory of boot0.bin (the container layer)

Complete meaningful string set (everything else is ciphertext):

- Image/module names: `bootloader` (0x440), `M7firmware` (0xC040), chunk ids `TBLD`, `BLLK`, `BLFA`, `M7FW`, block id `BDIF`, table magic `PL*I`, header magic `IM*H`, auth/enc ids `PRAKTBIE`.
- **Partition names touched by the bootloader (PL*I table at 0x38000**, 32-byte entries `[attr u32][start][size][type u32][name 16B]`, parsed programmatically): `userarea` (attr 0, start 0x700000, type 12), `bootarea` (attr 1, start 0x1000, type 4), `bootloader` (attr 1, start 0, size 0xa0, type 2), `pli` (0xa0/4), `bd_info` (0xa4/4), `fc_fw` (0xa8/0x800), `gpt_pri` (0/0x4000), `env` (0x4000/0x4000), `amt` (0x8000/0x4000), `cali` (0xc000/0x4000), `recovery` (0x10000/0x10000, type 2), `normal` (0x20000/0x4000, type 1 = A/B pair), `system` (0x24000/0x80000, type 1), `vendor` (0xa4000/0x40000, type 1), `cache` (0xe4000/0x40000), `userdata` (0x124000/0x3d8000), `blackbox` (0x4fc000/0x200000), `gpt_second` (0x6fc000/0x4000).
- Calibration of units: with start/size in KiB, `env` = 16 MiB starting at 16 MiB and `cali` = 16 MiB at 48 MiB — both **match the live 16 MiB dumps** (`blockpart-2026-12-05/dump-cali.img` = 16,777,216 B; env copy B at +0x800000 requires >8 MiB). ⚠️ The `normal`(16 MiB)/`system`(512 MiB) sizes are smaller than the shipped `normal.img` (28.1 MiB) / `system.img` (624 MiB) — the PL*I is evidently the bootloader's static read-map, not the authoritative GPT (the Linux GPT is p1–p24, `root/etc/mount/init.mount.rc:2-27`; it also has **no `recovery` partition**, while the PL*I reserves a 64 MiB `recovery`-named region at 64–128 MiB and `recovery.fstab` still references `/dev/block/by-name/recovery`, `root/etc/recovery.fstab:2` — stale platform bring-up leftovers).
- Tail marker: ASCII `im` at 0x3FFE00 of boot0 only (see §3.4).
- Entry point / load address: `entry` = 0xFFFB0000 (`IM*H`+0x90, LE u64) = `BLLK` chunk load address; `BLFA` loads at 0xFFFEA000 (also in `bootarea_goggles_BLLK.ini`/`_BLFA.ini`, `bootarea_goggles_head.ini`: `name=bootloader`, `pkg_format=2018`, `type=TBLD`, `modules=BLLK BLFA`).

### 1.5 Architecture

The AP SoC is DJI "Eagle" family, aarch64: `ro.product.cpu.abi=arm64-v8a` (`root/build.prop`), kernel DT compatibles `dji,e1e`/`dji,e3t`/`dji,eagle`/`dji,eagle2`/`dji,eagle3` (strings in `root/bin/Image_k2`), DesignWare SDMMC host (`/devices/platform/soc/f0000000.ahb/f9304000.dwsd0/mmc_host/...`, `root_vendor/etc/fstab.e3t:8`). The LK body is not disassemblable (encrypted, §1.3); the same framework's radio-die LK is a Little Kernel ("LK Boot System End.", `S2LK`) and its fastboot identifies as `product: eagle-fpga`, `kernel: lk` (`findings/sdr/sparrow2-architecture.md:22`) — i.e. the same Eagle LK family. LK load/entry 0xFFFB0000.

### 1.6 String-set diff boot0 vs boot1

Identical plaintext: `IM*H` fields (sizes, name, type, entry), both chunk headers' static fields, the `PL*I` table, the 864 B head blob. Differing plaintext bytes: the 16-byte per-image `scram_key` (0x430/0xC030), `encr_cksum` (0x46C/0xC06C), the 32-byte payload digests (0x4A0/0xC0A0) and both RSA-3072 signatures (0x500/0xC00E0) — consistent with two different builds of the same image type. The *decrypted* payloads also differ (214,598/215,424 bytes) — two distinct LK builds (build dates 2026-06-09 vs 2026-03-25), not just re-signed copies.

---

## 2. Slot selection — env keys and decision logic

### 2.1 The live env (all 30 items, `blockpart-2026-12-05/envA.img`, UNR0 copy A, generation 4826; copy B gen 4825 = A−1)

| Key | Value (live) | Writer / consumer (verified) |
|---|---|---|
| `boot_partition1.slot` | `1` | read by UE `getCurrentBootPartition` (`UE:200791`); **no userspace writer** → LK/factory |
| `boot_partition2.slot` | `2` | read by UE (`UE:200801`) |
| `uuid` | `3327c26fdf004b5abea688634fbf1f3b` | present on live device; consumer not found in N3 userspace ⚠️ |
| `slot_1.system_new_ranges` / `system_new_sha1` | ranges string / `cdf32dc3…` (= fw-1000 updater-script verified value) | written by OTA updater-binary: `unrd -s slot_%d.%s_%s_ranges %s` / `…_sha1 %s` (strings in `OTA/META-INF/com/google/android/update-binary`) |
| `slot_1.system_zero_ranges` / `system_zero_sha1` | ranges / `353086cc…` | same updater command |
| `slot_1/2.status_bootable` | `1` | UE `setActiveBootSlot`/`setSlotAsUnbootable` (`UE:201065-201225`); read by `boot_control` (`slot_%d.status_%s`), and by LK (framework) |
| `slot_1/2.status_successful` | `1` | `setSlotAsUnbootable` writes `0`; `boot_control -m` (markBootSuccessful, run in `SCR/dji_e3t_platform_config.sh:278`) writes `1` |
| `slot_1/2.status_active` | `0` / `1` | UE `setActiveBootSlot` (sets target `1`, other `0`) |
| `slot_2.system_new_ranges/sha1`, `zero_ranges/sha1` | fw-0900-era values (`82c06636…`, `e10bc8e5…`) | updater |
| `boot.mode` | `none` | values seen: `none`, `recovery` (`dji_sys.c:11866` `system("unrd boot.mode recovery")`; `libeagle_md_up.so`: `unrd -s boot.mode none|recovery`), `factory_out` (`dji_sys.c:13164` greps env); read by UE recovery main (`UE:2749` `unrd -g boot.mode | grep none`), by `libupgrade_product.so` (`unrd boot.mode \| busybox grep recovery`), parsed by `dji_charger` from **cmdline** (`dji_charger.c:1599` → LK forwards `boot.mode=` to the kernel cmdline) |
| `force_ota` | `no` | reset by updater-script; consumers only in LK ⚠️ |
| `crash_counter` | `0` | reset by updater-script + `SCR/dji_e3t_platform_config.sh:275`; read by `dji_sys` event handler `sys_event_crash_counter_control @ 0x1b84f0` (`dji_sys.c:55805`); **incremented by LK** ⚠️ (framework evidence §3) |
| `wipe_counter` | `0` | same reset sites; LK consumer ⚠️ |
| `bootrom_change_num` | `0` | reset by `SCR/dji_e3t_platform_config.sh:276`; LK string `bootrom_change_num` + `switch the boot partition %u times in bootrom` (S2LK @0xf3b2) → counts LK-driven BootROM partition switches |
| `slot_switched` | absent (deleted) | deleted on successful boot (`SCR/dji_e3t_platform_config.sh:277` `unrd -d slot_switched`) → set by LK when it had to switch slots ⚠️ |
| `startup_counter` | int32 `0x1AD` = 429 boots (type 0x81 = int32) | read by `SCR/dji_e3t_platform_config.sh:314,322` (`unrd -i startup_counter` → `/data/boot/boot_count`); incremented per boot by LK ⚠️ |
| `lk_log_num`, `lk_log_1..lk_log_5` | `0` / absent after successful boot | **LK console log ring**: LK writes its last 5 boot logs as binary env items; extracted and deleted per boot by `SCR/save_lk_log.sh` (header comment: "lk log is stored at unrd, it will store last 5 logs") |
| `ap_pinmux_config` | absent (deleted) | binary item passed by LK to userspace (`unrd -b ap_pinmux_config /blackbox/system/ap_iomux_standard.dat` then `unrd -d`, `SCR/dji_e3t_platform_config.sh:309-311`) |
| `HW_VER` | `02.02.01.00` | hardware version |
| `dji.build.version` | `10.00.59.41` | 2805-image version of the running slot (= fw-0900's `zv300_2805_v10.00.59.41_20260325`) |
| `power.battery_reboot` | `cold_reboot` | power state handoff |
| `vdd_current_leakage1/2` | calibration values | factory |
| `DUMP_DTCM_TIME`, `DTCM`, `ITCM_DTCM` | `1` / dumps | FC/M7 TCM crash-dump channel (`SCR/fc_tcm_dump.sh`) |
| `HAVE_SCP_LOG`, `SCP_LOG` | — | SCP log channel (`SCR/scp_log.sh:6,65-66`) |
| `quiet`, `dji.dm_verity` | (test toggles) | `SCR/boottime_test.sh:8-16` — boot-time test keys the LK honors ⚠️(consumer=LK) |

UNR0 item type byte `1` = string, `0x81` = int32 (startup_counter); flags byte `0x01` normal, `0x03` on startup_counter (bit 0 = valid, extra bits = CLI `-u unerasable`/`-n negative` flags).

### 2.2 `getCurrentBootPartition @ 0x21e340` (UE, body hash `53c0635f575603c8`, identical in fw-0112→fw-1000 and 0900; decompiled `UE:200743-200846`)

1. Read `/proc/cmdline`; find `androidboot.slot_suffix=1` or `=2` → default current `uVar8` (1 if neither present); `uVar9` = the other index.
2. Read env `boot_partition1.slot` (`UE:200791`), `boot_partition2.slot` (`UE:200801`) via `unrd_get_string`.
3. Decision (labels p1/p2 = the two env values):
   - `p1=='1' && p2=='2'` (identity mapping) → return the **cmdline index** (`UE:200812-200817`).
   - `p1=='2' && p2=='1'` (swapped mapping) → return the **opposite** of the cmdline index (`UE:200818-200823`).
   - both keys **absent** (`iVar1==0 && iVar4==0`) → read `EXT_CSD[179]` via `mmc_utils_read_boot_en` (eMMC) or `ufs_utils_boot_en` (UFS) and return that raw value (`UE:200824-200838`).
   - any other combination (both `1`, both `2`, exactly one set) → `"Got boot partition error!"`, return 0 (`UE:200840-200844`).
4. `getCurrentSlot @ 0x21e570` (`UE:200850-200886`): just re-parses `androidboot.slot_suffix=1|2` from the cmdline, default 1 — used as the "software slot" axis.

Reading the two axes together (`[AB_OTA] current on slot %d and boot %d`, `UE:15295`): the cmdline `androidboot.slot_suffix` value is the **hardware boot-partition index** the device booted from (1 = `mmcblk0boot0` side, 2 = `boot1` side), and the env `boot_partition{1,2}.slot` pair is the **bind table** translating hw-partition → software slot (identity on the live device: 1→1, 2→2). The "swapped" branch and the radio-LK string `The illegal bind between slot and boot_partition.` (S2LK @0xf3b2) both exist to handle a non-identity bind. ⚠️ The alternate reading ("slot_suffix = software slot") is inconsistent with the swapped-branch code (it would return the wrong slot), so the hw-index reading is the one used here; the LK-internal writer of `slot_suffix` is not readable (LK encrypted).

### 2.3 Fallback order when the active slot is missing/failed

Verified pieces:
- env mapping keys absent → `EXT_CSD[179]>>3` raw value used as the slot index (`UE:200824-200838`) — the hardware register is the ground truth of last resort in userspace.
- `mmc_utils bootarea update` refuses to run unless `EXT_CSD[179]` currently selects boot partition **1 or 2** (value 0 or 3–7 → `"Boot partion %d enabled."` + abort, `MMC:7276-7283` in `do_bootarea_update @ 0x10bd30`).
- LK-side fallback (framework, S2LK strings @0xd4e7-0xd5f4): per-slot `status_bootable` consulted; `The current slot%d is unbootable, change slot` → `switch to slot_1/2 in next boot`; `all the two slots are unbootable` / `all bootable is 0` when neither is usable; `boot_info do not match bootrom_info` when the env bind disagrees with what the BootROM booted.
- ⚠️ The exact LK priority (cmdline default vs env vs EXT_CSD inside LK) and whether LK honors `status_successful` on the boot path are not decodable (encrypted body); the userspace mirrors (UE + `boot_control`) all gate on `status_bootable`/`status_active`.

No `boot_count` / `boot_retry` / `tries_remaining` keys exist on the AP side — the retry bookkeeping is `crash_counter` (global, int-like string) + per-slot `status_crashcounter` in the radio-LK framework (`S2LK`: `slot_1.status_crashcounter`, `slot_2.status_crashcounter`, `slot_%d : crash_counter is %d`).

---

## 3. Repeated boot failure → automatic slot switch

### 3.1 The counter chain (all verified except the LK increment site)

1. **LK increments/inspects `crash_counter`** (and the radio-framework's per-slot `status_crashcounter`) when the previous boot died abnormally — the reset reason reaches the LK ("reboot_reason number:%d, str:%s", `S2LK` @0xd5e2 area) and userspace mirrors it in `/sys/kernel/debug/boot_reason/sw_boot` (`duss_is_abnormal_boot` matches `Panic|panic|hung|crash|Watchdog`, `libduml_util.so.c:77849-77868`; hw counterpart `duss_get_hw_boot_reason` reads `.../hw_boot`). ⚠️ The increment and the threshold are inside the encrypted LK; the framework strings show the mechanism (`slot_%d : crash_counter is %d` → `switch to slot_N in next boot`), not the constant.
2. **On a successful boot the counters are cleared by userspace**: `unrd -s wipe_counter 0`, `unrd -s crash_counter 0`, `unrd -s bootrom_change_num 0`, `unrd -d slot_switched`, `boot_control -m`, then `unrd > /dev/kmsg` (full env dump into dmesg) — `SCR/dji_e3t_platform_config.sh:274-280` (identical script `fw-0112`→`fw-1000` and on G3 `fw-1400zv902`, i.e. **unchanged platform-wide**).
3. The updater also clears them after a completed OTA: `run_program("/sbin/unrd","-s","crash_counter","0")` etc. (fw-1000 `OTA/META-INF/com/google/android/updater-script`, last lines).

### 3.2 Watchdog reset → same slot or switch?

Both exist in the design: a single abnormal reboot only bumps `crash_counter` and the **same slot boots again**; once the LK's threshold is exceeded it prints `The current slot%d is unbootable, change slot` and writes `switch to slot_N in next boot` (S2LK @0xd4e7/@0xf3b2) — i.e. **automatic switch after repeated failures**, with the switch itself counted in `bootrom_change_num` ("switch the boot partition %u times in bootrom") because the LK also rewrites the BootROM partition selection. The threshold value is not recoverable from these artifacts ⚠️ (LK encrypted; nothing in userspace sets it; the kernel has no crash_counter strings either). The live unit shows the machinery *in use*: boot0 = staged fw-1000 bootarea while the device runs slot_2/fw-0900 (`dji.build.version=10.00.59.41`), i.e. an activated-then-abandoned slot state consistent with a fallback having occurred before the dump — the exact trigger is not recorded in the dumps ⚠️.

### 3.3 What the OTA does around the switch (complete verified sequence, `UE:15268-15310` + `UE:15738-15760` + updater-script)

1. `init()` (`UE:2222960 @0x21eb70`): detect `boot_device_type=ufs` in cmdline (else eMMC), wait ≤10 s for `/dev/block/by-name/env`, open `/dev/unrd`, alloc handle bound to the env partition.
2. `getCurrentSlot` / `getCurrentBootPartition` / `getCsdBootPartition` (`UE:15268-15270`).
3. If the env-derived boot partition ≠ raw `EXT_CSD[179]` value → `"[AB_OTA] repeat ota upgrade detected, reset csd boot partition"` → `setEnBootPartition(current)` (`UE:15287-15292`).
4. Target slot = other slot, target boot partition = other hw partition; `setSlotAsUnbootable(target_slot)` (clears `status_bootable`+`status_successful`) and `setBootForceRo(0)` (`UE:15304-15305`, force_ro = `echo 0/1 > /sys/block/mmcblk0boot{0,1}/force_ro`, `UE:200957-200966`).
5. `fork()+execv()` the OTA's `update-binary` → the updater-script runs (writes `system_2`/`vendor_2`/`normal_2`/`tos_2`/`scp_2` through the `/dev/block/mirror/*` inactive-slot devices, saves the range/sha1 pairs into env, stages `bootarea.img` to `/cache`).
6. On updater success: `setBootForceRo(1)` → `setActiveBootSlot(target)` (`slot_<t>.status_active="1"`, `slot_<t>.status_bootable="1"`, `slot_<other>.status_active="0"`; string constants `"1"`@0xEC93 / `"0"`@0xBA9C resolved from the ELF) → `setEnBootPartition(target_boot)` → `"OTA UPGRADE (A/B) INSTALL SUCCESS!!"` (`UE:15738-15760`).

### 3.4 `mmc_utils bootarea update` (the LK flashing step, `do_bootarea_update @ 0x10bd30`, `MMC:6963-7690`)

- Reads `EXT_CSD[179]` (`"ORIGN EXT_CSD_PART_CONFIG 0x%x"`, `"Current boot partion is Boot %d"`), requires the current selection to be 1 or 2, then **writes the OTA's `/cache/bootarea.img` to the INACTIVE hw boot partition** (`cat /cache/bootarea.img > /dev/block/mmcblk0boot0|boot1`), with 11 write/readback retries (`"mmc_util: retry!"`, md5 readback compare via `get_cmd_output`).
- Then zeroes the **last 512-byte sector of BOTH boot partitions**: `dd if=/dev/zero … seek=(EXT_CSD[226]×0x20000 − 0x200)` (BOOT_SIZE_MULT=32 → 4 MiB partitions → offset 0x3FFE00). This wipes whatever marker the bootloader stores there — and indeed boot0 currently carries a 2-byte ASCII `im` at exactly 0x3FFE00 (written by something after the last OTA) while boot1's is zero ⚠️ (marker semantics live in the LK; "install mark"/handoff suspected, unverified).
- It prints `"should Swith the boot partition to enable the new bootloader."` and returns **without** switching — the `EXT_CSD[179]` flip is step 3.6 above (`setEnBootPartition`), so a crash between 3.5 and 3.6 leaves a valid new LK on the inactive partition with the old one still selected (a recoverable intermediate state).

---

## 4. env (`UNR0`) corruption behavior and repair

### 4.1 Dual-copy selection (verified in `libunrd.so` `read_context @ 0x4900`, disassembled)

For each copy (A @0x0, B @0x800000 of the 16 MiB `env` partition):
- `head_size` must be 36 (`cmp w8, #0x24`, 0x49f8/0x4a90) → else `"head1 invalid"` / `"head2 invalid"` (strings at libunrd .rodata 0x1c9/0x2cf);
- header CRC32 (computed with the `head_crc` field zeroed) must match → else `"Header CRC err"` (0xca);
- then `generation` compares (`4abc-4aec`): highest wins; **ties → copy A**; the special cases `genA==-1 (erased) vs genB==0` → B, `genA==0 vs genB==-1` → A (an erased region always loses to a formatted one);
- items blob then validated with `items_crc` (crc32 over `data_len`, inner check fn @0x4c00) → `"ITEM CRC err"` / `"head size err"` / `"context[%d] items invalid"` / `"context empty"` (0xfc0) on failure.
This is the same parser the LK embeds (`S2LK`: `Header CRC err`, `ITEM CRC err`, `no unrd in two area`, `unrd size of env/fac/cali/crashcnt too big`, `unrd buffer overflow`) — the LK reads env/factory/cali and a `crashcnt` area through the same UNR0 code.

### 4.2 Behavior when a copy or an item is bad / both copies are bad

- One copy bad → the other wins by the rules above (verified). Live confirmation: envA gen 4826 / envB gen 4825 — a failed/truncated write of B cannot shadow the newer A, and vice versa.
- An item with a bad CRC → the whole *copy's* item set is rejected at load time (`ITEM CRC err` path returns failure for that copy); the older good copy serves.
- **Both copies bad**: libunrd yields `"context empty"`/error and an empty context (verified read-side). The userspace consumers then take their documented fallbacks: `getCurrentBootPartition` falls back to the raw `EXT_CSD[179]` value (`UE:200824-200838`) and `boot.mode`-dependent paths treat a missing key as "not none" (`unrd -g boot.mode | grep none` fails → recovery exits by rebooting, `UE:2749-2760`). ⚠️ The LK's and the `/dev/unrd` kernel driver's both-bad write behavior (does a fresh store start at generation 0 on copy A? are defaults synthesized?) cannot be read from these artifacts (driver is inside the encrypted primary kernel in `normal.img`; no `unrd` strings in `Image_k2`).

### 4.3 Repair from a live session — `unrd` (`/system/bin/unrd`, aarch64, present fw-0900 + fw-1000)

Full option set (strings from the binary):
```
unrd               # show all items          (dumps via libunrd read_context, read-only on the partition)
unrd key           # show value of key
unrd key value     # set value to key        (same as -s)
-s  --set          set key
-n  --set_negative set negative key
-g  --get          get key
-z  --setbinary / -b --binary          set/get binary key
-i  --int32 / -a  --int32               get/set int32
-l  --length        get length
-d  --delete        delete key
-r  --reset         clear erasable items
-c  --clear_all     clear all items
-S  --show          show environments
-u  --unerasable    set item unerasable
-p  --part          env partition, default /dev/block/platform/comip-mmc.1/by-name/env
```
- All writes go through `/dev/unrd` ioctls (alloc handle `0xc0087584`, release `0xc0087585`, flush/commit `0xc0087586`, set `0x40287581`, get `0x80287581`; payload = `[u32 handle][type u8=1][flags u8][klen u16][vlen u32][key 32B][value]`, matching the UNR0 item layout — `UE:2223472-2224600`, verified in `__unrd_set_string_with_flag @ 0x21ee70`); the `-p` path is passed to the driver in `unrd_alloc_handle`, so the same CLI services `env`, `cali_raw1/2`, `factory_raw` (used by `SCR/cali_alps_*.sh`, `SCR/cali_diopter.sh`).
- Practical repair: `unrd -s boot.mode none`, `unrd -s force_ota no`, `unrd -s crash_counter 0`, `unrd -s wipe_counter 0`, `unrd -s bootrom_change_num 0`, `unrd -d slot_switched`, `unrd -s boot_partition1.slot 1`, `unrd -s boot_partition2.slot 2`, `unrd -s slot_1.status_bootable 1`, `unrd -s slot_1.status_successful 1`, `unrd -s slot_1.status_active 0`, … (mirror of the active-slot state), `unrd -s slot_2.status_active 1`, then plain `unrd` to eyeball all 30 items; each write ends with `unrd_flush` (generation bump, alternating copy — behavior of the driver ⚠️).
- Deterministic offline fallback (no driver trust): rebuild both UNR0 copies by hand from the documented format (`findings/root-and-security/bootchain-ab-and-recovery.md` §2; header CRC with `head_crc` zeroed, `head_size=36`, items CRC over `data_len`) and `dd` copy A to offset 0 and copy B to 0x800000 of `/dev/block/by-name/env` (gen N / N−1). The format is fully specified by `read_context` + the live dumps, so this is verifiable offline before writing.

---

## 5. `EXT_CSD[179]` (PARTITION_CONFIG) — who writes it, value mapping, forcing the alternate LK

### 5.1 Writers (exhaustive on this platform)

| Writer | Where | Action |
|---|---|---|
| `dji_update_engine` `setEnBootPartition @ 0x21e640` → `mmc_utils_write_boot_en @ 0x21f1a0` → `__do_write_boot_en @ 0x21f250` | UE, called from the AB_OTA flow (after install, `UE:15750`) and the repeat-OTA resync (`UE:15288`) | `ioctl(fd=/dev/block/mmcblk0, 0xc048b300 /*MMC_IOC_CMD*/)`; read EXT_CSD, modify byte 0xB3, write back with arg `0x03B30001 \| (value<<8)`, opcode 6 (SWITCH), data.flags `0x49d` |
| `mmc_utils` `bootpart enable <partition> <send_ack> <device>` (`do_write_boot_en @ 0x107970`, disasm 0x77e0-0x7864) | standalone CLI (`/system/xbin/mmc_utils`, also `/sbin/mmc_utils` in the updater env) | identical mapping: read EXT_CSD[0xB3] at `sp+0xb3`, `orr #0x8`/`#0x10`/`#0x38`, ioctl `0xc048b300` with `w1=0x03B3B300`-style arg, index `0xB3`=179 at bits [23:16] |
| LK itself | framework string `switch the boot partition %u times in bootrom` + `bootrom_change_num` (S2LK) | ⚠️ rewrites the BootROM selection on fallback; body unreadable |
| BootROM | hardware | reads EXT_CSD[179] at every power-on to choose which hw boot partition to load |

Nothing else in the root tree touches `bootpart`/`bootarea` (grep over `root/bin/*.sh`, `root/etc/`, vendor tree — only `mmc_utils` and the recovery.fstab `/bootarea` mount of `mmcblk0boot0`).

### 5.2 Value mapping (verified in both writers' disassembly/decomp)

| `partition_number` argument | EXT_CSD[179] result (byte = old with:) | Meaning |
|---|---|---|
| `1` | `(old & ~0x30) \| 0x08` | **boot from hw boot partition 1 = `/dev/block/mmcblk0boot0`** |
| `2` | `(old & ~0x38) \| 0x10` | **boot from hw boot partition 2 = `/dev/block/mmcblk0boot1`** |
| `7` | `old \| 0x38` | user area, boot partitions not disabled (normal eMMC default) |
| (send_ack=1) | `\| 0x40` (bit 6) | boot-ack enable — set by both call sites (`(param_2 != 0) << 6`, `UE:202258`; `bfi w22, w10, #6, #1`, mmc_utils 0x7848) |
| — | bit 7 and bits [2:0] preserved | `& 0x80` and `& 0x3f` masks (`UE:202257`) |

The eMMC value → Linux node mapping is confirmed by `do_bootarea_update` (reads Boot value 2 → writes `/dev/block/mmcblk0boot0` and vice versa, `MMC:7276-7283`).

### 5.3 Forcing boot from the alternate LK (extends the documented `setEnBootPartition` path)

From a live (root) session, the exact env keys + hardware write to flip to the other bootloader generation, mirroring what the AB_OTA tail does (`UE:15738-15760`):

```sh
# 1) force_ro off for both boot partitions (setBootForceRo(0), UE:200957-200966)
echo 0 > /sys/block/mmcblk0boot0/force_ro ; echo 0 > /sys/block/mmcblk0boot1/force_ro
# 2) point the hardware at the other boot partition:
#    to boot the LK on mmcblk0boot1 (currently boot0):     value 2
#    to boot the LK on mmcblk0boot0:                       value 1
mmc_utils bootpart enable 2 1 /dev/block/mmcblk0        # = (csd&~0x38)|0x10|ack0x40
# 3) keep the env bind table consistent with what you booted (identity mapping = live state):
unrd -s boot_partition1.slot 1 ; unrd -s boot_partition2.slot 2
unrd -s boot.mode none ; unrd -s crash_counter 0 ; unrd -d slot_switched
# 4) verify:
mmc_utils extcsd read /dev/block/mmcblk0 | grep -i part_config   # "Boot partition [1|2] enable"
unrd                                                              # eyeball all 30 items
```
Verification without booting: `getCsdBootPartition @ 0x21e280` shows the canonical readback (`mmc_utils_read_boot_en` → `(EXT_CSD[179]>>3)&7`).

---

## 6. AP LK interactive surface

- **Console/log:** the LK's console output is persisted into the env partition as binary items `lk_log_1`..`lk_log_5` (ring of the last 5 boots, newest index in `lk_log_num`) and reaped after every successful boot by `SCR/save_lk_log.sh` into `/blackbox/system/lk_log_N.log`. So even without UART access, **the LK's last boots' logs are recoverable from the raw env partition** (offline UNR0 parse of binary items) or from a live `unrd -g lk_log_N`. Verbosity is env-controlled (`quiet` key, `SCR/boottime_test.sh:15`). The radio die's LK console is `/dev/ttyS1` (verified live, `findings/sdr/sparrow2-architecture.md`); the AP LK's UART ⚠️ not verifiable statically (no console= default in the encrypted kernel; `mp_state=production` + `secure_debug=0` on the production cmdline, per `findings/root-and-security/n3-root-and-persistence.md`).
- **USB fastboot:** `18d1:d00d` is the **radio** (Sparrow2) LK fastboot — `dji.json` `sdrs_agent_service/configuration/bootctrl/usb`: `btrom_pid "0040"`, `btloader_pid "d00d"`; live-verified `getvar:all` → `product: eagle-fpga`, `kernel: lk`, `version: 0.5` (`findings/sdr/sparrow2-architecture.md:5,21-22`). No AP-side btloader PID exists anywhere in `/etc` configs ⚠️ — whether the AP LK exposes fastboot (and with which VID/PID) is inside the encrypted body. The shared framework has full fastboot support (`S2LK`: `lib/fastboot/fastboot.c`, `fastboot_init()`, `fastboot: processing commands`, verbs `download:`, `flash:`, `erase:`, `getvar:`, `continue`, plus `[bfps] device boot1 erase ok/write ok` partition flashing), and the userspace `brload`/`fastboot` clients in `/system/bin` drive exactly that surface for the radio (`modem_ddr_load.sh:25-27`).
- **Rescue value of an AP LK console/fastboot (framework-level):** a fastboot-mode LK can `flash:` partition images and `erase:` partitions (framework), i.e. re-flash `normal`/`system`/`vendor` without Linux; `continue` resumes boot. ⚠️ AP-specific: unknown whether the N3 AP LK build enables fastboot or how it is entered (button combo/key detection unreadable).
- **Recovery (userspace, verified):** `dji_update_engine` embeds the whole AOSP recovery stack (`bootable/recovery/*.cpp` strings incl. `minadbd`): `adb sideload` (`sideload-host`, `/sideload/package.zip`), **"Apply update from SD card"** (the `sdcard0` voldmanaged slot in `root_vendor/etc/fstab.e3t:8`), `wipe_data`/`wipe_cache`/`wipe_ab`, `"boot-recovery"` BCB handling (⚠️ dead on N3 — the GPT has no `misc` partition, p1–p24 map in `root/etc/mount/init.mount.rc:2-27`, and `recovery.fstab` has no `/misc` entry, so `get_misc_blk_device` returns empty; env `boot.mode=recovery` is the live path: `dji_sys.c:11866-11868` `system("unrd boot.mode recovery"); system("reboot recovery")`). Recovery entry additionally reaches the updater via `boot.mode` checks (`libupgrade_product.so`: `unrd boot.mode | busybox grep recovery`; UE recovery main reboots unless `boot.mode` is `none`, `UE:2749`). How the LK translates `boot.mode` into the recovery ramdisk/cmdline is not readable ⚠️.

---

## 7. Rescue procedures (per failure mode)

Conventions: `mmc_utils` = `/system/xbin/mmc_utils`; `unrd` = `/system/bin/unrd`; the live dumps are in `artifacts/blockpart-2026-12-05/` and the golden images in `artifacts/fw-1000/ota/` (`bootarea.img` = the fw-1000 AP bootloader+M7 package). Every write below mutates the device — run against a backup first (`tools/safe-restore/safe_restore.py`, 9-gate flow, `findings/root-and-security/bootchain-ab-and-recovery.md` §4).

### 7.1 "Stuck on a bad slot" (system partition of the active slot is broken, LK still boots)

1. **Precondition:** a shell with root (session root via `dji_blackbox` 19/31 RCE → `boot-adb.sh`, `findings/root-and-security/n3-root-and-persistence.md`; the LK boots far enough for USB, else use 7.2/7.4).
2. **Action:** flip back to the other slot and boot it:
   ```sh
   unrd -s boot.mode none
   unrd -s slot_<good>.status_active 1 ; unrd -s slot_<good>.status_bootable 1 ; unrd -s slot_<good>.status_successful 1
   unrd -s slot_<bad>.status_active 0 ; unrd -s slot_<bad>.status_bootable 0 ; unrd -s slot_<bad>.status_successful 0
   unrd -d slot_switched ; unrd -s crash_counter 0 ; unrd -s bootrom_change_num 0
   # if the good slot lives on the other hw boot partition, also switch the LK (§5.3):
   mmc_utils bootpart enable <1|2> 1 /dev/block/mmcblk0
   reboot
   ```
   (Slot↔hw-partition correspondence = the `boot_partition{1,2}.slot` bind table; on the reference unit it is identity 1→1, 2→2.)
3. **Verification:** after reboot `unrd` shows the flipped `status_*`; `/proc/cmdline` shows the new `androidboot.slot_suffix=`; `dmesg` contains the `unrd` full dump from `dji_e3t_platform_config.sh` with `crash_counter=0`, `slot_switched` absent.

### 7.2 "Both slots bad" (system_1 and system_2 corrupt)

1. **Precondition:** LK still runs (either hw boot partition intact — check `mmc_utils extcsd read` + the §1 hashes) and a root session exists; the fw package is reachable (SD card in the `sdcard0` slot or `/cache`).
2. **Action (order of preference):**
   a. **Recovery sideload/SD install:** `unrd -s boot.mode recovery` + `reboot recovery` (the `dji_sys` sequence, `dji_sys.c:11866-11868`); in recovery use *Apply update from SD card* or `adb sideload V01.00.1000_zv300_dji_system.bin` — the embedded recovery (`minadbd`, `adb_install.cpp` strings in UE) writes the inactive slot through `/dev/block/mirror/*` and flips slots exactly per §3.3.
   b. **Manual re-flash of one slot from a live session** (no recovery needed): extract the OTA payload, then write the good images to the inactive partitions and re-run the AB_OTA tail of §3.3 (`setActiveBootSlot` + `setEnBootPartition` + counter resets). The `system`/`vendor` images are plain ext4 with the range/sha1 pairs recorded by the updater-script — verify with the same `range_sha1` values before booting.
3. **Verification:** `unrd` shows `slot_<new>.status_active=1`; `range_sha1_size` of the flashed partition matches the updater-script values (e.g. `normal_2` → `2c618323f46ef710a91fff5a0a768489644012ff`); boot completes and `dji.build.version` in env matches the package.

### 7.3 "env corrupt" (KV garbage / both UNR0 copies bad)

1. **Precondition:** root session alive; `/dev/block/by-name/env` readable (16 MiB). If the system cannot boot at all, this needs 7.4/7.5 first — env repair needs either the kernel's `/dev/unrd` or offline byte-level writes.
2. **Action (cheap → deterministic):**
   a. `unrd` (plain) — if it still lists items, only *some* state is broken: rewrite the slot keys per 7.1 and the counters per §4.3.
   b. `unrd -r` (clear erasable) / `unrd -c` (clear all) then re-set the minimum working set: `boot.mode=none`, `force_ota=no`, `crash_counter=0`, `wipe_counter=0`, `bootrom_change_num=0`, `boot_partition1.slot=1`, `boot_partition2.slot=2`, `slot_<N>.status_active=1`, `slot_<N>.status_bootable=1`, `slot_<N>.status_successful=1` for the slot you want, `status_active=0` for the other. ⚠️ Whether the kernel driver accepts writes into a both-copies-bad store is unverified — if `unrd -s` fails, use (c).
   c. **Byte-level rebuild:** compose a fresh UNR0 image offline (format in `bootchain-ab-and-recovery.md` §2 + the item header as verified in `__unrd_set_string_with_flag`: `[type=1][flags=1][klen][vlen][key 32B][value]`, CRC32 header with `head_crc` zeroed, items CRC32), write copy A (gen N) at offset 0 and copy B (gen N−1) at 0x800000 with `dd` to `/dev/block/by-name/env`, `sync`.
3. **Verification:** plain `unrd` lists the expected 30-key shape (§2.1); `getCurrentBootPartition` equivalent: `cat /proc/cmdline` (slot_suffix) vs `mmc_utils extcsd read /dev/block/mmcblk0 | grep -i part_config` — with the bind keys present these must agree; boot and confirm `unrd > /dev/kmsg` in dmesg.

### 7.4 "LK A dead" (one hw boot partition corrupted, e.g. a failed bootarea write)

1. **Precondition:** the OTHER boot partition is intact and `EXT_CSD[179]` still selects the dead one (the device powers into a hang). If the intact LK is the active one, nothing to do. If a root session is still reachable (Linux can boot from the good LK — e.g. after a fallback), repair in-session; otherwise hardware flashing is required (⚠️ no AP BootROM USB recovery exists — the Sparrow2 BootROM `2ca3:0040` rescues only the radio die, `bootchain-ab-and-recovery.md` §1).
2. **Action (from the session booted via the good LK):**
   ```sh
   echo 0 > /sys/block/mmcblk0boot0/force_ro ; echo 0 > /sys/block/mmcblk0boot1/force_ro
   # restore the dead partition from a backup (bootarea.img = fw-1000 package == boot0 reference):
   cat bootarea.img > /dev/block/mmcblk0boot<X>       # exactly what mmc_utils does, MMC:7321-7322
   dd if=/dev/zero of=/dev/block/mmcblk0boot<X> bs=1 seek=<len(bootarea.img)> count=$((4194304-len(bootarea.img)))
   sha256sum /dev/block/mmcblk0boot<X>                # clean restore = 0fe184d5ea19ed318d405fb25e7cc83ad74ae2e74ba250a4bf5994d5080d3003
   # re-point the hardware at the good partition and rebalance:
   mmc_utils bootpart enable <good> 1 /dev/block/mmcblk0
   unrd -s boot_partition1.slot 1 ; unrd -s boot_partition2.slot 2   # keep the bind identity
   unrd -s crash_counter 0 ; unrd -d slot_switched
   ```
   The OTA path itself self-heals this state: with `EXT_CSD[179]` pointing at the healthy partition, `mmc_utils bootarea update` writes the *other* one (`MMC:7276-7290`) — so applying the fw-1000 package from recovery/SD (7.2a) after forcing the healthy partition active restores both.
3. **Verification:** `sha256sum /dev/block/mmcblk0boot<X>` = `0fe184d5…` (bootarea.img zero-padded to 4 MiB; the current live boot0 differs from this only by the `im` marker sector, §3.4 — its full hash is `664fdc90…`); `extcsd read` shows PARTITION_CONFIG byte with bits[5:3] = the chosen partition; first boot after the fix shows a fresh `lk_log_1` item (LK logging works) and `startup_counter` incremented.

### 7.5 Cross-cutting notes

- `mmcblk0rpmb` is write-once hardware — never targeted by any tool here.
- The updater's own protection: `bootarea.img` anti-rollback byte is checked by the embedded recovery (`"Anti-rollback value in image header: "`, `UE:13786-13796`) — with all observed images carrying `anti_version=0` (`IM*H`+0x23) this gate is currently inert, but re-check per package.
- The last 512 B of each boot partition is scrubbed on every OTA (§3.4) and boot0 currently holds a 2-byte `im` marker there — if hand-crafting bootarea images, leave that sector zero (matching the OTA artifact) and let the device write its own marker.
- After ANY env/boot-partition surgery, leave `boot.mode=none` — a leftover `boot.mode=recovery` makes the recovery main reboot/shutdown-loop instead of returning to normal boot (`UE:2749-2760`).

---

## 8. Open questions

1. **LK internals** (slot-choice priority inside LK, crash_counter threshold, EXT_CSD rewrite on fallback, fastboot command set, entry into recovery/fastboot modes, the `im` last-sector marker, `BDIF`/`pli`/`bd_info` semantics): need the inner-layer key (efuse-derived; `S2LK` shows the keymgr path) or an LK ram/console dump. The plaintext radio LK (`artifacts/sparrow2-plaintext/lk_bllk.bin`) is the same framework and the best reference for all of these.
2. **`/dev/block/mirror/*` creation** — the inactive-slot alias devices used by the updater are not created by any readable rc/binary; presumably the encrypted primary kernel. Verify live via `/proc/partitions` + `ls -l /dev/block/mirror` under the 7.1 session.
3. **`slot_suffix` semantics under a swapped bind** (§2.2): the hw-index reading is the only one consistent with the code, but the LK's cmdline writer is unreadable — confirm on a device by switching the bind and diffing `slot_suffix` (⚠️ do not do this on the primary unit without a backup).
4. **Kernel `/dev/unrd` driver both-bad behavior** (does a fresh store start at gen 0 copy A; are defaults synthesized for `boot.mode`): inside the encrypted `normal.img` kernel; testable per §7.3b.
5. **`recovery` PL*I region vs GPT**: the bootloader's map reserves 64 MiB named `recovery` at 64–128 MiB and `recovery.fstab` references `by-name/recovery`, but the live GPT (p1–p24) has no such partition — establish whether that region is covered by `scp/scp_2`/`tos/tos_2` (legacy eagle naming) with a live `sgdisk -p` dump.
6. **The live unit's history** (was fw-1000 ever activated on slot_1/boot0, or only staged?): would be settled by the `lk_log_*` items of the pre-dump boots (lost — reaped by `save_lk_log.sh` into `/blackbox/system/lk_log_*.log`, which were not archived).

## Boot chain overview

### Bootchain A/B Slots, `UNR0` Format & Safe Recovery

**Confirmed (static `dji_update_engine` RE + live read-only dumps on N3 `fw 0900`):**
The goggles have **no recovery partition**. Redundancy consists of A/B GPT slots (`normal`, `system`, `vendor`, `scp`, `tos` + `*_2`), dual hardware eMMC boot partitions (`mmcblk0boot0`/`boot1`, 4 MiB each outside GPT containing LK + TOS), and a dual-copy `UNR0` key-value `env` partition (`16 MiB` at `mmcblk0p2`).

---

#### 1. Partition Map & Brick Vectors

- **GPT (`mmcblk0p1..p24`):** `gpt`, `env`, `panic`, `factory`, `cali`, `meta_raw`, `scp`/`scp_2`, `tos`/`tos_2`, `normal`/`normal_2`, `system`/`system_2`, `vendor`/`vendor_2`, `factory_raw`, `cali_raw1`, `cali_raw2`, `cache`, `blackbox`, `userdata`, `upgrade`, `media`.
- **Outside GPT:** `mmcblk0boot0`, `mmcblk0boot1` (4 MiB each; bit-exact match to `bootarea.img` from OTA packages), and `mmcblk0rpmb` (write-once hardware — **never touch**).
- **Highest brick risks:** Corrupting both `boot0` and `boot1` (no AP BootROM recovery exists; Sparrow2 BootROM `2ca3:0040` rescues **only** the radio die), or corrupting `env`.

---

#### 2. `UNR0` Key-Value Format (`env`, `factory_raw`, `cali_raw1`)

Verified live against both dual copies (`@0x0` Copy A, `@0x800000` Copy B on `env`):

| Offset | Size | Field | Notes |
|---|---:|---|---|
| `0x00` | 4 | `magic` | `"UNR0"` |
| `0x04` | 2 | `magic2` | `0x5aa5` |
| `0x06` | 2 | `pad` | `0x0000` |
| `0x08` | 4 | `reserved` | `0` |
| `0x0c` | 4 | `head_size` | `0x24` (36 bytes) |
| `0x10` | 4 | `head_crc` | `crc32(head[0x00:0x24])` with `0x10..0x13` zeroed (ISO-HDLC) |
| `0x14` | 4 | `generation` | Write commit ordinal (`B = A - 1`; bumps even on no-op writes; highest wins) |
| `0x18` | 4 | `item_count` | Number of appended KV items |
| `0x1c` | 4 | `data_len` | Total byte length of items |
| `0x20` | 4 | `items_crc` | `crc32(items[0x24 : 0x24 + data_len])` (little-endian `u32`, unauthenticated) |

Each KV item at `0x24+`: `[type u8][flags u8][klen u16][vlen u32]` + 32-byte key area (`+0x08`) + value (`+0x28`), padded to 4-byte alignment (`0x28 + align4(vlen)`).

---

#### 3. A/B Slot Read & Write Chain (`dji_update_engine`)

1. **Read order (`getCurrentBootPartition @ 0x21e340`):**
   `/proc/cmdline` (`slot_suffix`) is read **first** as default → `env` (`boot_partition1/2.slot`) acts as override/mapping → `EXT_CSD` (`mmc_utils_read_boot_en`) is read **only** if both `env` items are absent.
2. **Write path (`setActiveBootSlot @ 0x21e920` + `setEnBootPartition @ 0x21e640`):**
   Updates `slot_<N>.status_active`, `slot_<N>.status_bootable`, `slot_<N>.status_successful` via `unrd_set_string` + `unrd_flush` **AND** writes eMMC `EXT_CSD[179]` via `ioctl(fd, 0xc048b300, ...)` (`MMC_IOC_CMD`) on the main block node (with `/sys/block/mmcblk0boot{0,1}/force_ro` toggles).
3. **Readback note:** `dji_update_engine`'s MD5 readback check logs `"check fail!"` on mismatch but still prints `"update ok"` — never interrupt a live flash.

---

#### 4. Safe Backup, Restore & Die Rescue

- [`tools/safe-restore/safe_restore.py`](../../tools/safe-restore/safe_restore.py) implements double-verified SHA-256 partition backups and a **9-gate** restore flow (`--write`, SHA-256/size/SKU checks, active-slot guard, `--allow-bootloader`, `--allow-env`, hard `rpmb` block, rw-mount check, and mandatory post-write readback).
- [`tools/safe-restore/rescue_die.py`](../../tools/safe-restore/rescue_die.py) automates the volatile BootROM → LK rescue verification for a looping or unresponsive Sparrow2 die.
