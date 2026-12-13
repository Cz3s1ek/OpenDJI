# ZV900 (Goggles 2) Firmware Package Matrix

**Status: ✅ all public ZV900 packages downloaded and SHA-256 verified on 2026-12-13. The binaries are kept off-repo; only this manifest is committed.**

Source: the DankDroneDownloader web catalog (`https://www.dankdronedownloader.com/DDD2/app`) which serves the original DJI packages. The 11 versions below are the complete ZV900 catalog exposed there.

> **Safety:** these packages are for offline analysis only. Do not run DJI Assistant or any updater against the borrowed goggles; do not flash these images. The unit on the bench is a loaner.

| Version | Category | Package | Size (B) | SHA-256 |
|---|---|---|---:|---|
| `01.01.0000` | Other | `V01.01.0000_zv900_dji_system.bin` | 185589760 | `943E88AE96F1BCA051EE80AE82B189F96220F7FD2AA41D35012568A92512045C` |
| `01.02.0000` | Other | `V01.02.0000_zv900_dji_system.bin` | 194385920 | `C2FE799598E64FAFABEA53D0F5A0AE03F5CC39D86408019C5935D3BEF461EB64` |
| `01.03.0000` | Other | `V01.03.0000_zv900_dji_system.bin` | 206888960 | `DA68F0934F4D84E30D7B9C7A02D1189EAF22E3A4DF75268040601B302AEEE776` |
| `01.04.0000` | Other | `V01.04.0000_zv900_dji_system.bin` | 207134720 | `664D420E2545EE56CB9EBAD0171EC082E3D2AF01EDCA2FB73D7E990935589A92` |
| `01.05.0000` | Aircraft | `V01.05.0000_zv900_dji_system.bin` | 222033920 | `5AEE1A6835C0396A495173B75A8648FE783DFCA26003D297195A4B1C69DE5676` |
| `01.06.0000` | Other | `V01.06.0000_zv900_dji_system.bin` | 216586240 | `3F5774A74EEC82247190F4BCBA0698180750B70DB8145A736AE30C6F1357CDD9` |
| `01.07.0000` | Other | `V01.07.0000_zv900_dji_system.bin` | 228075520 | `9E3C0879FF7835C23D047A4EB2513EFA3E562091F677FD10359B255885F424EE` |
| `01.08.0000` | Other | `V01.08.0000_zv900_dji_system.bin` | 230615040 | `8B2106243C0404ABD597DEF28B5A4B9AE35BCDCC70BA27EEFA9FE575883FE1A6` |
| `01.09.0000` | Other | `V01.09.0000_zv900_dji_system.bin` | 232540160 | `ADA4A84E97773D1393E5752F10E0E58C8319686AD8CB5EA155BC5A2966DD8BC4` |
| `01.10.0000` | Other | `V01.10.0000_zv900_dji_system.bin` | 231843840 | `F68AC8D9CDD0C68D53B3A7CD957371CF83010E0B962B096ACD0B9F029F746CBC` |
| `01.13.0000` | Other | `V01.13.0000_zv900_dji_system.bin` | 232724480 | `AB3B21A28CD1449DCEF306854539B36ECCB21D240DE5FE05B3B0A63D3BD8D175` |

Bench copy: `/home/lenny/dji-firmware/zv900/` (2.3 GiB) with `manifest.tsv`. The packages are not part of the repository.

## Notes

| Package | `2805` module version |
|---|---|
| `01.01.0000` | `10.01.27.52` |
| `01.02.0000` | `10.00.50.55` |
| `01.03.0000` | `10.00.60.36` |
| `01.04.0000` | `10.00.60.48` |
| `01.05.0000` | `10.00.70.96` |
| `01.06.0000` | `10.05.00.78` |
| `01.07.0000` | `10.05.72.11` |
| `01.08.0000` | `10.00.74.76` |
| `01.09.0000` | `10.05.75.27` |
| `01.10.0000` | `10.00.79.45` |
| `01.13.0000` | `10.00.81.94` |
| **bench unit** | **`10.00.81.84`** (no matching package) |


- `01.05.0000` is the build the public Goggles 2 root vector targets (`10.00.70.96`, V01.05).
- `01.13.0000` is the latest package in this catalog; its main module is `zv900_2805_v10.00.81.94_20260605.pro.fw.sig` (232,552,288 B), `UFIE`/`PRAK`, and the package SHA-256 is `AB3B21A2…D175` (matches the archive's 01.13.0000 note).
- The bench unit reports `ro.dji.build.version=10.00.81.84`, which sits **just
  below the 01.13 module (`10.00.81.94`) and above 01.10 (`10.00.79.45`)**. The
  catalog has no 01.11/01.12, so the unit is one of those unlisted builds; it is
  older than the patched `10.00.81.97` (the GxVRX "V01.14" build). Treat the
  unit as a distinct build until a matching package is found.
- The Pigeon sub-images (`normal.img`/`cp.img`/`info.img`) are inside the main AP package and are the layer decrypted offline in [`../sdr/pigeon-zv900-architecture.md`](../sdr/pigeon-zv900-architecture.md).

## Downgrade / anti-rollback (2026-12-13)

**Package level: no anti-rollback floor.** Every one of the 11 packages has
`antirollback="0"` / `antirollback_ext="cn:0"` / `enforce="0"` /
`enforce_ext="cn:0"` on the `<release>` element, and the main `ZV900_E3T`
module's `IM*H` header has `anti_version=0`. The package itself therefore does
not request a minimum version.

**Device level: RPMB is the gate.** The ZV900 host ships
`/system/xbin/dji_update_engine` (1,883,408 B) with the same
`verify_package` + RPMB stack seen on N3/G3:

```text
(profile) begin verify_package
(profile) end verify_package
RPMB read counter operation failed, retcode 0x%04x
RPMB operation failed, retcode 0x%04x
RPMB MAC missmatch
RPMB ioctl failed
[AB_OTA] current on slot %d and boot %d
[AB_OTA] Success switch to slot %d and boot partition %d !
```

The repo's N3/G3 finding applies: `firmware.antirollback` is TEE/RPMB, no
`unrd` command can lower it, and the RPMB anti-rollback TA is never skipped.
Live `unrd` on the bench unit shows no `firmware.antirollback` key, both slots
bootable/successful, active slot 2, `boot.mode=none`, `force_ota=no`,
`crash_counter=0`, `bootrom_change_num=0`; `boot_control` reports `current slot
is 2`. That is a healthy A/B state, not proof that a downgrade will pass.

**Verdict:** a downgrade is **not package-blocked**, but it is **not proven
allowed** on ZV900 either. The RPMB counter/TEE gate is the deciding factor and
has not been tested. Do not attempt a downgrade on the loaner; a sacrificial
unit or a full backup/recovery plan plus a read-only RPMB/update-engine study
is required first.

## Community A/B rollback (Mad's Tech) — applicability

The community repair trick "downgrade to the factory/lowest visible build in DJI
Assistant, then upgrade back to the highest" is a real A/B rewrite: the updater
writes the **inactive** slot, marks it bootable, switches, and the second pass
rewrites the other slot. It can repair corrupted `system`/`vendor`/`normal`
copies as long as the bootloader and update engine still run. It does **not**
bypass the RPMB anti-rollback TEE.

ZV900 matches that mechanism:

- `dji_update_engine` has `[AB_OTA] current on slot %d and boot %d`,
  `[AB_OTA] Success switch to slot %d and boot partition %d !`,
  `boot_partition%d.slot`, `slot_%d.status_%s`, and the `verify_package` +
  RPMB counter/MAC stack.
- Live `unrd`: active slot **2**, `slot_1`/`slot_2` both bootable/successful,
  `boot.mode=none`, `force_ota=no`, `crash_counter=0`,
  `bootrom_change_num=0`; `boot_control` reports `current slot is 2`.
- Package level: all 11 public packages are `antirollback="0"`/`enforce="0"`,
  main `IM*H` `anti_version=0`. The lowest package in the DDD catalog is
  `01.01.0000`; DJI Assistant's "factory" build may be lower and is not in the
  public catalog.
- Device level: the RPMB counter/TEE is the gate. If the unit's counter is at
  the current level, a downgrade may be refused even with a `0` package. The
  A/B design should keep the old slot bootable on a failed update, but a bad
  bootloader/env write is not covered by that fallback.

**Community evidence (Mad's Tech, 2026-12):** he reports having flashed the
ZV900 firmware set up and down while hunting holes, and that one does not get
stuck on a higher version. Our package data is consistent with that: every
public package is `antirollback="0"` / `enforce="0"` and the main `IM*H`
`anti_version=0`, so the version gate appears open. The remaining risk is a
different one: power loss during an inactive-slot/bootloader/env write, or a
DJI Assistant failure on a rooted unit — not an anti-rollback lock. Treat the
version gate as open; treat the brick vectors as separate.

**Recommendation:** on the loaner, take a full `safe_restore` kit and verify it
before any rollback; use the normal DJI Assistant update path (not manual
`fastboot`/`boot0`/`env` writes) and a stable charger. The unit is currently
healthy and already rooted, and the Pigeon LK path is live, so a downgrade is
not required for the current SDR work.

---

## AP module (`2805`) is `UFIE`-sealed — no offline extraction (2026-12-13)

The package `.bin` is a plain **tar** archive: `zv900.cfg.sig` (3,200 B XML),
the `2803` CPLD module (164,128 B) and the `2805` `ZV900_E3T` module. The
`2805` module is an `IM*H` v2 container with `auth=PRAK`, **`enc=UFIE`** —
e.g. `01.05.0000`: 221,856,288 B, header `0xE0`, signature `0x180`.

We tried every public UFIE key in the o-gs `dji_imah_fwsig.py` table
(`UFIE-2018-01`, `-2018-07`, `-2019-11`, `-2020-04`, `-2021-06`, `-2021-08`)
with `-u -k PRAK-2020-01 -k <UFIE>`:

| Key | Decrypted-chunk checksum | Payload head |
|---|---|---|
| `UFIE-2018-01` | **fail** | high-entropy garbage |
| `UFIE-2018-07` | **fail** | high-entropy garbage |
| `UFIE-2019-11` | **fail** | high-entropy garbage |
| `UFIE-2020-04` | **fail** | high-entropy garbage |
| `UFIE-2021-06` | **fail** | high-entropy garbage |
| `UFIE-2021-08` | **fail** | high-entropy garbage |

All six also fail the RSA head-signature check (expected: `PRAK-2020-01` is a
different key family). `01.13.0000` is `PRAK`/`UFIE` as well.

**Consequence:** the AP rootfs (`dji_glasses`, `libew_gls.so`,
`libdji_display.so`, `libwlm*`, `app_liveview_pipe.json`,
`zv90x_gui_disp.json`, `recorder_cfg.json`) **cannot be extracted from the
public packages**. The only sources are (a) the unit itself, or (b) a future
UFIE key leak. The guarded read-only puller for the display set is
[`tools/g2/pull_display.sh`](../../tools/g2/pull_display.sh); it refuses to run
while the Pigeon die is under manual control (`dji.sdrs_agent_service=0`, or
BootROM `2ca3:0040` / LK `18d1:d00d` present).

This also means the Pigeon images we decrypted (`normal.img`, `cp.img`,
`info.img`) came from the unit's `/vendor/modem_firmware/pigeon/`, not from the
package — they are `TBIE`, a different container family than the AP module.

---

## Catalog-wide payload scan — no version is extractable (2026-12-13)

To rule out the possibility that some release ships an unsealed payload (older
build, engineering drop, partial package), every package in the catalog was
scanned end to end for a plaintext ELF header and for an ext4 superblock magic:

| Package | Size | `\x7fELF` hits | ext4 magic hits |
|---|---:|---:|---:|
| `01.01.0000` | 185.6 MB | 0 | 2,869 |
| `01.02.0000` | 194.4 MB | 0 | 2,964 |
| `01.03.0000` | 206.9 MB | 0 | 3,230 |
| `01.04.0000` | 207.1 MB | 0 | 3,194 |
| `01.05.0000` | 222.0 MB | 0 | 3,405 |
| `01.06.0000` | 216.6 MB | 0 | 3,289 |
| `01.07.0000` | 228.1 MB | 0 | 3,564 |
| `01.08.0000` | 230.6 MB | 0 | 3,556 |
| `01.09.0000` | 232.5 MB | 0 | 3,502 |
| `01.10.0000` | 231.8 MB | 0 | 3,537 |
| `01.13.0000` | 232.7 MB | 0 | 3,528 |

**Not one ELF header in 2.3 GB of packages.** The ext4 counts are byte-pair
coincidences in ciphertext, not superblocks — a real ext4 volume would carry a
contiguous inode table and a matching group descriptor, which none of these
offsets have.

So the `UFIE` seal is applied to the whole catalog, not just the two releases
tested earlier in detail. Per-version binaries exist nowhere in the packages;
the only source for ZV900 code is a live unit (or a future key).

Consequence for coverage claims: the ZV900 decompile pass describes **one
release tree — the build running on the bench unit** — and a per-release index
for the other ten versions is not achievable from public packages.

