# odji-mods — On-Device Mod Framework for DJI Goggles 2 / Goggles 3 / Goggles N3

For G2, see the [VIDEO0 display mod](mods/g2-video0/README.md) and [analog video bench guide](../docs/guides/g2-analog.md).

> **Status:** Active MIT-licensed mod framework (`libodji_loader.so` + UI/SDR
> mods) built with Android NDK r27c (API 28, bionic). Zero DJI vendor code or
> binaries are included or redistributed.
>
> Related findings:
> [`../findings/mods-and-ui/mod-framework-and-bionic.md`](../findings/mods-and-ui/mod-framework-and-bionic.md)
> and
> [`../findings/mods-and-ui/display-compositor-and-ui.md`](../findings/mods-and-ui/display-compositor-and-ui.md).

## Why

We want full control over our **own hardware** on our own terms: no accounts,
no device-locked tokens, no proprietary plugins, and no vendor binaries in the
repository. This directory provides the `LD_PRELOAD` loader, crash guard,
mod API, and the on-device UI/SDR companion mods for the internal Sparrow2
analog SDR stack ([`../sdr/README.md`](../sdr/README.md)).

## Design

An `LD_PRELOAD` loader (`libodji_loader.so`) runs inside `dji_glasses`, manages
a boot crash guard and kill switch, and loads opt-in `*.so` mods implementing
`odji_mod_entry()`. Everything here is original MIT code; see `NOTICE` for
pattern attribution.

```text
host PC (Linux/Windows)                       goggles (Android 9, aarch64)
───────────────────────                       ────────────────────────────
mods/host/*.py                                /data/local/tmp/odji/ (or /vendor/)
  ├── install_mods.py    ── adb root ──►        ├── libodji_loader.so
  ├── field_daemon.py                           ├── mods/mod_*.so
  └── mod_toggle.py                             └── DISABLED / frames / loader.log / mods.{list,available}
```

- **Loader (`loader/loader.c`):** constructor → flock crash guard → scan mods
  dir → `dlopen` each `*.so` → `dlsym("odji_mod_entry")` → API version check →
  `init()`. Watchdog marks a boot clean after 30 s; 5 unclean boots inside 120 s
  writes `DISABLED` and reverts to stock.
- **Mod API (`api.h`, `hookkit.h`):** exports `odji_mod_t`, `odji_flag_enabled()`,
  `odji_health_frame()`, and inline-hook helpers.
- **`mods.list` / `mods.available`:** the loader publishes the loaded set
  (`so name version`) and every `.so` plus its enable-marker state. The
  `analog-menu` MODS page toggles `enabled/<so>` markers (self-disable is
  refused) and prompts for a UI restart; the loader applies the new set on
  the next start.
- **Write scope:** `/data/local/tmp/odji/` (zero partition writes; used by
  `sdr/odji_analog_start.sh`) or flat files in `/vendor/` via
  `tools/root/vendor_push.py` when running inside the `dji_services` SELinux
  domain. Never `/system` (dm-verity), never OTP/RPMB.

> **Bionic API 28 constraint:** An `LD_PRELOAD`ed `.so` that references
> `stdio`/`pthread`/`dirent` symbols can deadlock `dji_glasses` at startup
> (`futex_wait`). Keep early byte-stream hooks 100% syscall-based.

## Mod catalog

The table links to modules with individual guides.

| Mod | What it does |
|---|---|
| [`analog-menu`](mods/analog-menu/README.md) | ODJI settings UI: DIGITAL ↔ ANALOG, band grid, sounds, backgrounds, themes |
| [`sdr-view`](mods/sdr-view/README.md) | Live Sparrow2 RF spectrum / waterfall / analog video overlay |
| [`display-hook`](mods/display-hook/README.md) | Pass-through interposition & repush for `duss_hal_display_push_frame` |
| [`menu-inject`](mods/menu-inject/README.md) | Native "ODJI" row in DJI's left sidebar (fw 0900) |
| [`input-guard`](mods/input-guard/README.md) | Mutes stock EW input while the overlay is open |
| [`overlay-panel`](mods/overlay-panel/README.md) | On-screen status window (N3) |
| [`g2-video0`](mods/g2-video0/README.md) | Direct `VIDEO0` hardware-plane renderer for Goggles 2 (`ZV900`) |
| [`sounds`](mods/sounds/README.md) | Mutable buzzer policy (off / UI-only / all) |
| [`buzzer-mute`](mods/buzzer-mute/README.md) | Silence the N3 PWM button beeps |
| [`background`](mods/background/README.md) | Moddable home background & screensaver |
| [`clip-poll`](mods/clip-poll/README.md) | Answers DJI's 1 Hz O4 background-clip query from cache in analog |
| [`capture`](mods/capture/README.md) | Live 1920×1080 ARGB screenshot |
| [`pc-display`](mods/pc-display/README.md) | PC → N3 H.264 receiver + OMX tunnel |
| [`compositor-hook`](mods/compositor-hook/README.md) | DJI compositor postprocess callback |
| [`hdvt-channel`](mods/hdvt-channel/README.md) | Observe/seed the HdvtManager channel list |
| [`wms-bitrate`](mods/wms-bitrate/README.md) | Air-link port/bitrate control (WMS) |
| [`wms-probe`](mods/wms-probe/README.md) | Read-only dump of the WMS software link table |

### Module directories without individual guides

These entries describe repository coverage. Their inclusion does not establish
device compatibility or test status.

[`duml-probe`](mods/duml-probe/) · [`duss-probe`](mods/duss-probe/) · [`ftp-creds-watch`](mods/ftp-creds-watch/) · [`memfd-probe`](mods/memfd-probe/) · [`mount-test`](mods/mount-test/) · [`resource-redirect`](mods/resource-redirect/) · [`sdr-status`](mods/sdr-status/) · [`usb-adb-toggle`](mods/usb-adb-toggle/) · [`vendor-test`](mods/vendor-test/)

### Host tools

[`host/README-manager.md`](host/README-manager.md) (one control plane for list/enable/install/start), [`host/termux-field.md`](host/termux-field.md) (field package from a phone), [`host/ELF-VALIDATION.md`](host/ELF-VALIDATION.md) (offline ELF validation before install).

## Layout

```text
mods/
├── README.md              This file
├── LICENSE                MIT license
├── NOTICE                 Pattern attribution (no third-party code copied)
├── api.h                  Mod API (odji_mod_t, flag toggles, render health)
├── hookkit.h              AArch64 inline hook helpers
├── Makefile               Cross-build (NDK r27c) + host tests
├── Dockerfile             NDK r27c API 28 builder image
├── loader/                LD_PRELOAD loader + host unit tests
├── mods/                  Active UI/SDR mods
│   ├── analog-menu/       ODJI settings UI (v0.4.0: DIGITAL<->ANALOG, 11x8 band grid, sounds, backgrounds, themes)
│   ├── sdr-view/          Companion live RF spectrum / waterfall / FM video canvas overlay
│   ├── display-hook/      Pass-through interposition & repush for duss_hal_display_push_frame
│   ├── menu-inject/       Injects native "ODJI" row into DJI's left sidebar (fw 0900)
│   ├── input-guard/       Mutes EwBspKey/TouchEventProcess (PLT) while overlay is open
│   ├── sounds/            Mutable buzzer policy (off / UI-only / all) via buzzer_* interposition
│   ├── background/        Home background + screensaver from /data/local/tmp/odji/bg
│   └── clip-poll/         Answers DJI's 1 Hz O4 background-clip query from cache in analog
└── host/                  Host-side Python helpers
    ├── install_mods.py    Read-only --probe + guarded installer (--yes --i-own-this-device)
    ├── field_daemon.py    Host-side auto-injection, render watchdog, and --dim powersave
    ├── analog_theme.py    Theme validator and palette scaffolder for analog-menu
    ├── background.py      Prepare/push 1920x1080 home + 2304x1080 idle pictures
    ├── mod_toggle.py      Per-mod enabled/<so> marker CLI
    ├── menu_actions.py    Host poller/trigger for menu.cmd
    └── test_field_health.py Offline unit tests for field_daemon health parsing
```

`display-hook`, `sounds`, `background`, `input-guard` and `clip-poll` interpose
host symbols, so `install_mods.py` adds them to `LD_PRELOAD` (`INTERPOSING_MODS`)
as well as the loader's scan directory. `analog-menu` creates/removes
`/data/local/tmp/odji/overlay-on` with its panel, which is the switch
`input-guard` uses to mute the stock EW input path.

## Per-Mod Enable Markers & Runtime Flags

- If `/data/local/tmp/odji/enabled/` exists, the loader only loads mods with a
  matching marker file (`enabled/mod_analog_menu.so`). Manage with
  `python3 mods/host/mod_toggle.py --list|--enable|--disable`.
- Runtime flags (`rt-*` under `/data/local/tmp/odji/`) are cleared by the loader
  at init; persistent flags (`<mod-id>`) survive reboots; `DISABLED` disables
  everything.

## Render Health

Producers call `odji_health_frame()`. The loader writes `<state>/frames`
(`frames=<n> health=<0|1>`) every second and refuses to mark a boot clean until
frames are flowing when a producer is active. `field_daemon.py` monitors the
same file and falls back to stock UI on a black-screen boot.

## Build & Test

Cross-build for aarch64 against **bionic** (API 28):

```sh
cd mods
make docker        # builds NDK r27c Docker image and outputs .so files to mods/build/
# or with NDK on PATH:
make               # uses aarch64-linux-android28-clang
```

Host-only syntax checks and unit tests (no device or NDK required):

```sh
cd mods
make check-host
make test-host
```

## Install & Recovery

```sh
python3 mods/host/install_mods.py --probe
python3 mods/host/install_mods.py --dev-root /data/local/tmp/odji --yes --i-own-this-device
```

Or use the one-command internal SDR + UI launcher:

```sh
./sdr/odji_analog_start.sh
./sdr/odji_analog_start.sh --stop   # restore stock 2ca3:1020
```

Kill switch: `adb shell 'touch /data/local/tmp/odji/DISABLED'` + restart UI, or
power-cycle the goggles.
