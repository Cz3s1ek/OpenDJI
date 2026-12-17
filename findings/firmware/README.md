# Firmware and media

[All findings](../README.md) · [Function index across releases](../reversing/FUNCTION_INDEX.md)

[O3 and O4 compatibility](o3-compat-on-goggles.md) compares official support with firmware evidence.

## Builds by model

| Goggles | Start here | Related evidence |
|---|---|---|
| G2 | [ZV900 matrix](zv900-firmware-matrix.md) | [Media and playback](../mods-and-ui/g2-media.md) |
| G3 | [Build requirements](g3-build-support-requirements.md) | [Build variants](../sdr/sparrow2-g3-1600-variants-and-selinux.md) |
| N3 | [ZV300 matrix](zv300-firmware-matrix.md) | [Storage and recording](n3-on-device-storage.md) · [Recovery evidence](../root-and-security/n3-recovery-evidence.md) |

## Catalog and analysis notes

| Document | Summary | Status |
|---|---|---|
| [`firmware/zv900-firmware-matrix.md`](zv900-firmware-matrix.md) | ZV900 (Goggles 2) public firmware catalog: `01.01.0000`–`01.13.0000`, sizes/SHA-256, 01.05 root target, 01.13 module, bench build `10.00.81.84` gap; packages kept off-repo | ✅ downloaded/verified |
| [`firmware/zv900-ghidra-pass.md`](zv900-ghidra-pass.md) | Full offline Ghidra 12.2 pass over ZV900: 9 host ELFs + 132 Pigeon rootfs ELFs + 6 ARM raw images (147 programs, 139,550 functions), key SDR/DUSS/AMT/boot functions, raw load addresses; DSP `X164/X450/X451` unsupported | ✅ offline |
| [`firmware/zv300-firmware-matrix.md`](zv300-firmware-matrix.md) | ZV300 `0112`–`1300` SHA-256 catalog (`antirollback=0`), 12-dimension security audit (`otacerts` testkey, `/xbin/su`), `0900→1000` diff, downgrade routes | ✅ |
| [`firmware/decompilation-map.md`](decompilation-map.md) | ZV300 `0900` 601-ELF inventory (`335,189` functions), subsystem map, `wlm_cfg.json` & `disp_agent` glue | ✅ |

For analog video, see [host CPU and media service observations](analog-cpu-re.md).
