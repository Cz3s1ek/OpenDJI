# OpenDJI

**An open research library and toolkit for DJI hardware, firmware and interoperability.**

Explore how radio signals become video, how devices exchange messages and how
the on-device interface works. The [technical findings](findings/README.md)
connect measurements and firmware analysis to the [tools](tools/README.md),
[receiver software](sdr/README.md) and [UI mods](mods/README.md).

**[Explore the interactive flow index →](https://lap87.github.io/OpenDJI/)** · [Offline version and data](docs/README.md#flow-index)

Trace a menu action to its source, filter by device or check which steps
still need hardware verification.

## Device coverage

The current hardware studies cover three headsets. Each result applies to
the model, firmware and test conditions in its source.

| Model | Device | Radio | Start here |
|---|---|---|---|
| DJI Goggles 2 (G2) | `ZV900` | Pigeon | [Analog video](docs/guides/g2-analog.md) · [Media playback](findings/mods-and-ui/g2-media.md) · [Firmware matrix](findings/firmware/zv900-firmware-matrix.md) |
| DJI Goggles 3 (G3) | `ZV902` | Sparrow2 | [Quick start](#quick-start) · [Build requirements](findings/firmware/g3-build-support-requirements.md) |
| DJI Goggles N3 | `ZV300` | Sparrow2 | [Quick start](#quick-start) · [Firmware matrix](findings/firmware/zv300-firmware-matrix.md) |

> **Scope & Safety:** Strictly for **personally owned hardware**, **receive-only** RF operation (TXDFE register space is hard-blocked in software), and **interoperability/repair**. No DJI firmware binaries, proprietary tools, keys, or flight logs are included in this repository.

---

## Research and verification status

| Area | Evidence | Observations and limits |
|---|---|---|
| **[G2 analog video](docs/guides/g2-analog.md)** | ✅ Bench verified (G2) | The internal Pigeon receiver decoded live NTSC video in colour on the G2 OLEDs. The [VIDEO0 mod](mods/mods/g2-video0/README.md) displays video beneath the stock OSD. |
| **Sparrow2 radio on retail hardware** | ✅ Live (N3 `0900` & G3 `1400`) | `gpio0` pulse → BootROM `2ca3:0040` → `usbfs`-only `brload` → Little Kernel `18d1:d00d` (`eagle-fpga`), interactive `/dev/ttyS1` console (`20` cmds), and **all 6 die images decrypted to plaintext** on both N3 and G3. |
| **Internal 5.8 GHz SDR & 2×2 MIMO I/Q** | ✅ Live (N3 `0900` & G3 `1400`) | Volatile Cortex-M7 AP hook (`s2_ap_hook.c` @ `0x00051000`, `s2_ap_hook.bin` / `s2_ap_hook_g3.bin`) opens `usb0bulk10` (`27.37 MB/s` N3 / `27.47 MB/s` G3 USB 3.0), captures live **`15.36 / 30.72 / 61.44 MSPS`** I/Q from `RXDFE2/3`, locks Raceband R1–R8 (`92–163 ms` G3), and expands Band 4 to **`5470.5–5969.5 MHz`**. |
| **Live SDR Daemon & UI Bridge** | ✅ Live (N3 & G3) | Static ARM64 `s2_sdr_daemon` (`105 KB`, zero libc/libm) integrates `fm_cvbs_demod.c`, runs a 47/67-channel 5.8 GHz scanner, `<100 ms` `DIGITAL ↔ ANALOG` switch (`CMD_RESTORE_DIGITAL`), `25.52 MB/s` `CMD_IQ_STREAM_RAW`, and live over-the-air 5.8 GHz NTSC analog FPV video decoding directly on G3 (`5805 MHz` A4, `-38 dBm`). |
| **ADB Root on N3 & G3** | ✅ Live | N3 `fw 0900`: `dji_blackbox` `19/31` RCE + `sys_perf` / host auto-root (`u:r:su:s0`). G3 `fw 1400`: `adb_enable.py` (`07/60..65`). |
| **Partition backup and radio recovery** | ⚠️ Selftest Pass | 9-gate `safe_restore.py` (`backup` / `verify` / `restore`) and BootROM → LK `rescue_die.py`. |
| **On-Device Mod Framework (`mods/`)** | ✅ / ⚠️ Host | MIT `LD_PRELOAD` loader with `flock` crash guard, `analog-menu` v0.3.0, `sdr-view`, `menu-inject`, `display-hook`, `input-guard`. |

---

## Receiver architecture

### G2 · Pigeon

The [Pigeon radio](findings/sdr/pigeon-zv900-architecture.md) sends FM samples over USB to `pigeon_sdr_daemon` on the E3T host. The daemon decodes the video and writes frames to shared memory for the display mods.

### G3 and N3 · Sparrow2

```text
Sparrow2 Die (Cortex-M7 AP + L1C + RXDFE2/3)
  │  Volatile LK bringup (sdr/s2_ap_bringup.py):
  │   - L1C Band 4 expanded 5470.5–5969.5 MHz (NF 0x08ec..0x0adf)
  │   - s2_ap_hook.bin @ 0x00051000 (MPU R12 SHARERAM RW, TXDFE blocked)
  │   - usb0bulk10 (2ca3:1020 iface 10, ep 0x0b/0x8b, USB 3.0 5000 Mbps)
  ▼
E3T ARM64 Linux: /data/local/tmp/s2_sdr_daemon (-nostdlib)
  ├── reads  /data/local/tmp/odji/menu.cmd       ("analog" / "close")
  ├── reads  /data/local/tmp/odji/analog.cmd     (set-mode, search, capture)
  ├── writes /data/local/tmp/odji/analog.status  (signal_db, temp_c, scan_mask)
  └── writes /data/local/tmp/odji/sdr-canvas.bin (640x360 ARGB FFT + waterfall)
        │
        ▼
dji_glasses (libodji_loader.so → /data/local/tmp/odji/mods/)
  ├── mod_display_hook.so   (duss_hal_display_push_frame interposition + repush)
  ├── mod_menu_inject.so    (injects "ODJI" row into stock sidebar)
  ├── mod_analog_menu.so    (v0.3.0 settings menu: DIGITAL<->ANALOG, 11x8 grid, themes)
  ├── mod_sdr_view.so       (blits sdr-canvas.bin 2x @ 1280x720 + BACK long-press)
  └── mod_input_guard.so    (mutes stock EW input while overlay is active)
```

---

## Flow index examples

Explore [analog video on Pigeon](https://lap87.github.io/OpenDJI/#g2-analog),
[O3 compatibility](https://lap87.github.io/OpenDJI/#o3-support) and
[AP8 field updates](https://lap87.github.io/OpenDJI/#status-ap8_published).

## Repository Layout

| Directory | Purpose |
|---|---|
| [`sdr/`](sdr/README.md) | [G2 Pigeon receiver](docs/guides/g2-analog.md) and G3/N3 Sparrow2 stack including Cortex-M7 hook, ARM64 `s2_sdr_daemon`, freestanding `fm_cvbs_demod`, `usbfs`-only `die_probe`, LK dumper, and one-command launcher |
| [`apps/`](apps/README.md) | Application layer on the `odji-sensor-v1` API: live antenna heatmap, coarse direction finder, passive motion score and host-side black-box ring |
| [`docs/`](docs/README.md) | [G2 analog video](docs/guides/g2-analog.md), [G2 media](findings/mods-and-ui/g2-media.md) and the `odji-sensor-v1` contract between the sensor core and applications |
| [`mods/`](mods/README.md) | MIT `LD_PRELOAD` mod loader, crash guard, UI/SDR companion mods (`g2-video0`, `analog-menu`, `sdr-view`, `display-hook`, `menu-inject`, `input-guard`), and host tools |
| [`tools/`](tools/README.md) | [G2 Pigeon tools](tools/pigeon/README.md), host toolbox for DUML protocol (`tools/duml/`), N3/G3 ADB root & die status (`tools/root/`), and multi-gated partition backup/recovery (`tools/safe-restore/`) |
| [`findings/`](findings/README.md) | Synthesized, verified technical findings on Pigeon and Sparrow2 SDR, root/SELinux/bootchain, mods/display, DUML/DUSS, and firmware matrices |
| [Archive](archive/README.md) | Superseded experiments and earlier development notes |

---

## Quick Start

### Goggles 2 (G2)

Follow the [G2 analog bench guide](docs/guides/g2-analog.md) for the [G2 launcher](sdr/g2_analog_start.sh), tuning limits and restore procedure. The Sparrow2 commands below apply only to G3 and N3.

### Goggles 3 and Goggles N3

#### 1. ADB Root

- **Goggles N3 (`fw 01.00.0900`):**
  ```sh
  # Probe the blackbox RCE handler (dry-run first, then --send --yes)
  python3 tools/duml/exp_blackbox_rce.py --probe --send --yes

  # Enable ADB root session (or run tools/root/n3_auto_root.sh on Linux host)
  python3 tools/duml/exp_blackbox_rce.py --cmd "foo;sh /data/dji/boot-adb.sh" --send --yes
  ```
- **Goggles 3 (`fw 01.00.1400`):**
  ```sh
  python3 tools/root/adb_enable.py --send --yes
  ```

#### 2. Back Up Your Partitions First (Read-Only)

Before modifying anything, take a double-verified SHA-256 backup of all partitions (see [`tools/safe-restore/README.md`](tools/safe-restore/README.md)):

```sh
python3 tools/safe-restore/safe_restore.py backup --out ~/goggles-backup
```

#### 3. Build & Launch the Internal Sparrow2 SDR Stack

`sdr/s2_ap_bringup.py` and `sdr/sparrow2_lk_dump.py` auto-detect both **Goggles N3 (`e3t_zv300`)** and **Goggles 3 (`e3t_zv902`)**, and run on both Linux and Windows (`libusb-win32` + WSL2 toolchain).

```sh
# 1. Cross-compile Sparrow2 Cortex-M7 hooks (N3 + G3) + ARM64 daemon + usbfs die_probe
./sdr/build.sh

# 2. Cross-compile UI/SDR mods via Android NDK r27c Docker image
make -C mods docker

# 3. Volatile bringup + deploy to /data/local/tmp/odji/ + 47-ch scan
./sdr/odji_analog_start.sh

# 4. Restore 100% stock Sparrow2 anytime (zero persistent flash writes)
./sdr/odji_analog_start.sh --stop
```

---

## License

Code and documentation are licensed under the **MIT License** — see [`LICENSE`](LICENSE) (and [`mods/NOTICE`](mods/NOTICE) for pattern attributions).

---

## Contributing

Pull requests need to be original work (or derived from public documentation), rebased on `main`, with the required `test` check green. What is accepted and what is not is spelled out in [`CONTRIBUTING.md`](CONTRIBUTING.md).
