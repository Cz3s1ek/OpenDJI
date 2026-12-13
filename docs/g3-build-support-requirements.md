# Goggles 3 build support: what a second OS target needs per build

Reference: [`earlynerd/second-sight`](https://github.com/earlynerd/second-sight)
builds an SD-card operating system for the Goggles 3 and pins one retail build
(`35808` / firmware `01.00.1500`). Extending it to another build means
re-deriving the values in its `constants.py`. This note records which of those
values are stable across builds and which are not, measured read-only on a G3
running a different build.

## Measured unit

| Property | Value |
|---|---|
| `ro.build.version.incremental` | `32055` |
| `ro.build.display.id` | `e3t_zv902-userdebug 9 PD1A.180720.031 32055 test-keys` |
| Kernel release (`uname -r`) | `5.4.123-rt59-g9f5c230d0af7-ab32055` |
| `KERNEL_VERSION_PREFIX` equivalent | `#4 SMP PREEMPT_RT ` |

The kernel release carries the Android incremental build as its `-ab` suffix, so
the release string, not the firmware version, identifies the build a profile
belongs to. The prefix (`#4 SMP PREEMPT_RT `) matched the 35808 constant
exactly.

## Values that are identical to the 35808 profile

These hashes matched the second-sight 35808 constants byte for byte, so a new
build reuses them unchanged:

| File | SHA-256 |
|---|---|
| `/vendor/lib64/gps.default.so` | `57a7043d91e83775ac792c641e122f5cfc61703ce01225d068bc6d34dda79cfe` |
| `/vendor/firmware/iris/iris6.fw` | `a5a14e1fc1f9fd01f16e4c93bdabfe1fe9faac8921e5c823d728418145c3d858` |
| `/vendor/firmware/iris/p11_iris6_ccf1b.fw` | `2c3328904409f90765f0ea8fed4af3956f6b170647e19873112b4f1119afd6fb` |
| `/vendor/firmware/iris/p11_iris6_ccf2b.fw` | `2f67c4ec82d27c6b8700b235831b911074ef91000263ad8b8cb469ecd91b4f2e` |
| `/vendor/firmware/iris/p11_iris6_ccf3b.fw` | `85833ca56484c91f2539bb3d38b683d4fd4f3ebb2dc2cad149610e021e3495a7` |
| `/system/bin/product_config.sh` | `00de97f581aecf7b2b7c7442598a0fbc0582495d32ee2590966dd0a543e47c5b` |
| `/system/etc/dji.json` | `3d2858884dfb10e2d3d1f7af6b85f9204efb5ca7f8b6c819c4bdd85277eded95` |
| `/vendor/etc/fstab.e3t` | `757ce6df4cf1b6cb55e167b244c91016bec699ba0c077452d263ffa8e754ba7e` |
| `/system/etc/media_storage_conf.json` | `4c43620bcf1b32832ce7c59a4eaa2e914e6e073c8e9edb14d7e9935460e9d709` |

Thirteen init files in `/system/etc/init` also matched the 35808 table
unchanged: `dji_camera3`, `dji_charger`, `dji_ftpd`, `dji_glasses`,
`dji_media_player`, `dji_media_server`, `dji_system`, `init.e3t`, `init.log`,
`logd`, `servicemanager`, `tombstoned`, `vold`.

The build additionally ships init files that the 35808 table does not list
(`dji_hms`, `dji_sec`, `dji_upgrade`, `djiconfigstore`, `init.boot`,
`init.e3t.usb`, `irisdbgd`, `lmkd`, `logtagd`, `netd`, `upgrade_test`,
`wait_for_keymaster`), so a profile must be built from the full set present on
the target, not from the 35808 list.

## Values that differ per build

| Item | 32055 |
|---|---|
| `/vendor/build.prop` | `8ac06fe5bff90fc2151eca48d609d835ec4889034d4958b1e278bd7036118984` |
| `/system/build.prop` | `03c88a2cc7c0857f559827c21969c3485eeafff4cc15f25b961336497f1dfcf7` |
| Kernel release suffix | `-ab32055` |

## Values that could not be read on this unit

The root shell on this build is confined by DJI's LSM, which denied:

- `/proc/version`, `/proc/kallsyms`, `/proc/iomem`, `dmesg`, `getenforce`
- `/init.rc`, `/init.devtmpfs.rc`, `/init.environ.rc`
- `/dev/mem` reads return a constant `0x67` fill rather than physical memory

The kernel partition (`/dev/block/by-name/normal`) is readable but holds the
same `IM*H` container with `enc_key=TBIE` as the OTA package; the key in hand
does not decrypt it (chunk checksum mismatch), so the kernel image itself is not
available this way either.

Consequently these 35808 constants still have no derivation path on a unit in
this state:

- `INIT_OFFSET`, `INIT_PHYS_START`, `INIT_SIZE`, `INIT_TEXT_SIZE`
  (`_sinittext`/`_einittext` live in the kernel image)
- `KERNEL_IMAGE_SIZE`
- `STOCK_INIT_TEXT_SHA256`, `STOCK_SYSTEM_MAP_SHA256`, `STOCK_FDT_SHA256`
- `STOCK_INIT_BIN_SHA256`, `STOCK_LOGO_SHA256`, `STOCK_ROOT_FILES` (root
  `init*.rc`), `STOCK_EARLY_MOUNT_RC_SHA256`

`STOCK_VENDOR_BUILD_PROP_SHA256` is readable — it is the `/vendor/build.prop`
value above.

## What this means for a 1400 or 1600 profile

Roughly three quarters of a profile is available read-only from a stock unit:
the identity values, every `/system` and `/vendor` file hash that does not live
behind the init or kernel boundary, and the module list.

The remaining quarter is exactly the set that needs either the kernel image or
SELinux turned permissive, and the permissive toggle itself is build-specific
(it patches `selinux_state`, whose address differs per kernel build). Breaking
that circle needs one of:

1. the TBIE key for the kernel container on that build, or
2. a boot-state change on the unit that lifts the LSM confinement, or
3. the build's kernel image obtained from another source.

Until then, a 1400/1600 profile can be assembled with the file hashes and
identity fields, but cannot be completed or validated.
