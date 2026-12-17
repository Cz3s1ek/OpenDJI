# Goggles N3 on-device storage and recording

The DJI media configuration identifies **microSD as the master storage device**.
OpenDJI's analog menu has a separate settings store and a text queue. There is
no demonstrated connection from its record action to a movie writer.

This note covers the five media JSON files, the declarations of four relevant
services, prior observations of background playback, and the OpenDJI menu and
SDR daemon. It is not a complete list of DJI services or their runtime interfaces.
The archive contains 42 service declarations in 29 top-level system init files
for ZV300 0900. That count excludes other directories and says nothing about
which processes are running.

## Evidence on 2026-12-12

The connected N3 reported build 29024. All five files under `/system/etc` had
the same SHA-256 as the ZV300 01.00.0900 archive. Paths and line numbers below
refer to that version. A match verifies the files only.

| File | SHA-256 |
|---|---|
| `media_storage_conf.json` | `4c43620bcf1b32832ce7c59a4eaa2e914e6e073c8e9edb14d7e9935460e9d709` |
| `recorder_cfg.json` | `c109eeba3702c3accf85090dfef147755a1860000904008bbaaaa85befcbbe55` |
| `media_file2.json` | `95c1e204639e65c1b82e248e54dc7965a12bb843e4dc801fef5d86e03044e7f7` |
| `media_file2_setting.json` | `eeda35ff9e4b07dbf2de4dd810504d1b631360ad47a4a345e5f0d9af6d27a77d` |
| `dji_media_service.json` | `9668d6065b4cc583405207cb7768ba28fed4b638389ccbea53c0facddeac1ef2` |

### Storage names

Read the type, index and root together in `media_storage_conf.json` lines 2–22.
The names INTERNAL and EXTERNAL0 are **logical indices**.

| Physical medium | Index suffix | Root | Master | Visible flag | Speed check |
|---|---|---|---|---|---|
| Removable microSD | `INTERNAL` | `/mnt/media_rw/sdcard0` | yes | true | yes |
| Built-in eMMC | `EXTERNAL0` | `/mnt/media_rw/emulated` | no | false | no |

The archived vendor `etc/fstab.e3t` lines 6–7 label these volumes SD_Card
and InternalStorage respectively. The emulated entry carries `no_exportpc`.
This is consistent with the distinction between the media volumes. It does
not establish exclusive ownership during a USB transfer.

In the attached ADB shell, only the emulated volume was visible at those
mount points, with a capacity of 143,104 KiB (139.75 MiB). The shell did not
show the 64 GB card mounted at the configured card root. We did not observe
the media process's view during that test or measure either view with the
cable disconnected. Do not infer access rights from the visibility flag or
create a directory in place of a missing volume.

### Media roles and evidence

The archive declares `dji_glasses`, `dji_media_server`, `dji_media_player`
and `vold` in their corresponding `etc/init/*.rc` files. The UI and media
server are also linked by the project's [background playback observations](analog-cpu-re.md#7-the-background-clip-polling-loop-57--of-all-four-cores).
The player and volume manager declarations alone establish no active call chain.

All 11 entries in `dji_media_service.json` lines 3–38 are accounted for below.
Modules are configuration entries within a service, not eleven proven processes.

| Entries | Configured state | Interpretation |
|---|---|---|
| `event_client`, `media_binder` | loadable | Event and media communication components |
| `storage_manager`, `media_file` | loadable | Volume selection and file management |
| `media_recorder`, `media_player` | loadable | Recording and playback capabilities |
| `duss_dds`, `media_editor`, `mdc_server` | not loadable | Disabled in this configuration |
| `aux_service_mode_controller`, `sysmode` | supportable | Separate support flags, no loadable field |

The default mode is `liveview`. Local and remote playback are marked supported.
The configuration does not identify a supported third-party recording API.

| Operation | Evidence | What remains unknown |
|---|---|---|
| Normal DVR | `recorder_cfg.json` lines 2–40 and 41–84 describe a live-view input, YUV split, AVC/H.264 encoder, JPEG thumbnail and default MP4 sink. Video only. | Actual active profile, output path and finalization for a particular clip |
| Background recorder | `BackgroundRecord` shares the normal graph. Its separate muxer is `ldremux`. Prior code analysis traces background MOV lookup on `emulated` via the glasses' RecordManager and media server. | Whether a normal recording uses that location. A lookup alone does not establish a write. |
| Stream output | `RecordStreamSink` is enabled and shares the normal graph. `3DVideoRecord` is disabled. | No evidence that this stream output accepts an OpenDJI input or persists a file. |
| File naming | `media_file2.json` lines 24–36 and 70–71 define a DCF rule with directories 100–999, suffix `MEDIA`, prefix `DJI_`, and MP4/MOV recognition. `media_file2_setting.json` starts DCF at 100. | No exact current folder, filename, or selected rule was measured. |

### OpenDJI commands, storage and acknowledgements

Reviewed [analog_menu.c](../../mods/mods/analog-menu/analog_menu.c) and
[s2_sdr_daemon.c](../../sdr/s2_sdr_daemon.c) at `6391212`. OpenDJI uses
`/data/local/tmp/odji` by default. These are OpenDJI file contracts. They
are distinct from DJI's media configuration.

| Operation | Producer → consumer | Result |
|---|---|---|
| Save/load picture | `am_input` → `am_append_cmd` | Three slot choices produce `save-preset N` and `load-preset N`. The current SDR daemon has no corresponding command handlers. Menu messages alone cannot confirm persistence. |
| Apply settings | `am_write_conf` → `analog.conf` → `am_settings_parse` | The menu flushes and closes a temporary file before renaming it. This does not establish durability on power loss. |
| Record / gallery | `am_input` → `am_append_cmd` → `analog.cmd` | No matching `record-toggle` or `open-gallery` handler was found in the reviewed SDR daemon. |
| Recording status | `write_analog_status` → `analog.status` → `am_status_parse` | The menu initializes recording to zero and preserves the previous value when absent. The daemon omits this field. START or STOP may therefore reflect a default or an old value. |
| Preview / capture | SDR daemon → canvas or capture data | `sdr-canvas.bin` and `sdr-canvas.shm` carry display pixels. The daemon's `capture` branch saves IQ samples. The menu's `analog-shot.ppm` is one still frame. None is a completed movie. |

The missing steps for OpenDJI DVR are a confirmed source of the desired
frames, a consumer that starts and stops a recorder, an output volume
available to that writer, and a finalization result identifying a playable
file. Track a request, a running recording and a completed file separately.

## eMMC wear: the SD-first rule

The built-in eMMC is the boot and OS medium, not a scratch volume. The data
slice exposed to Android on N3 measured 139.75 MiB (see above), and the device
has no user-replaceable path to it.

Other owners have reported that one of the storage slots starts behaving badly
after modding with projects that wrote to the device without safeguards. This
project has not reproduced that failure, so treat it as a field report rather
than a measured result — but the asymmetry is real: a worn or corrupted eMMC
has no consumer-level recovery path, while a card can simply be swapped.

Consequences for OpenDJI work:

- **Writes go to the microSD**, not to eMMC: logs, captures, recordings,
  presets that must survive a reboot, and any long-running state.
- **RAM or `tmpfs` for scratch.** Anything that is re-written per frame, per
  sample block or per menu refresh belongs in memory.
- **`/data/local/tmp` is for short-lived files only.** Clean up when the
  operation ends; do not leave a persistent working tree there.
- **Never write to `/vendor`**, and treat any component that persists state as
  suspect until its write path is known.
- **Keep a stock dump** of boot, vendor and calibration partitions before
  modding, so a misbehaving slot can be diagnosed against a known-good image.

The same logic is why an alternative operating system belongs on the card: the
external SD rootfs leaves eMMC untouched, is re-creatable if it breaks, and
cannot brick the boot medium by filling it. See
[`earlynerd/second-sight`](https://github.com/earlynerd/second-sight) for a G3
implementation of that approach.

## Historical picture-slot implementation

The earlier `n3-on-device-storage.md` in the [documentation at c27c543](https://github.com/LAP87/OpenDJI/tree/c27c5437934d34f22fd5c3caf79d50cf0c5248a7/docs)
cited `cf924f2` as its review base. It described a separate menu variant.
The current tree lacks `am_picture_action` and the associated slot tests.
Keep the following results scoped to that report.

- `am_input` called `am_picture_action` for three versioned files,
  `picture-1.conf` through `picture-3.conf`. Loading a valid slot changed
  six picture fields. A failed load preserved the previous in-memory values.
  The implementation left the DJI settings store untouched.
- The host tests covered all slots, fresh config reads, unrelated settings,
  invalid input and failed replacement. The menu synced the staged file
  before renaming it. Directory durability after power loss and permissions
  on a physical N3 remained untested.
- The report identified no consumer for record or gallery requests in the
  daemon parser (lines 2219–2547) or elsewhere in the checked source.
  Its status writer (lines 1047–1148) omitted `recording`. Missing or
  invalid reports displayed UNKNOWN in statistics and TOGGLE on the menu
  row. A stale valid report could retain the last state. Those line ranges
  and labels refer to the earlier review only.

## Verification levels

- **ADB file service** used an isolated directory under the OpenDJI data
  directory. A 56-byte synthetic profile and a 179,644-byte MP4 matched
  SHA-256 after readback. The host decoded 60 frames of the two-second
  640×360 H.264 pattern. Temporary files were removed. The ADB shell was
  privileged. This proves neither a menu write nor SD access.
- **Host menu tests** cover the record row for explicit on/off values.
  Earlier notes about local picture-slot file tests belong to a different
  implementation. Those tests are absent from this checkout.
- **Stock DVR reference** is described in the [DJI Goggles N3 manual, section 5.4](https://dl.djicdn.com/downloads/DJI_Goggles_N3/DJI_Goggles_N3_User_Manual_en.pdf#page=20).
  On a supported pairing with Record With set to both aircraft and goggles,
  goggles save the live view to microSD when aircraft video recording starts.
  This establishes intended product behavior separately from OpenDJI.

For a controlled reference, use a short stationary stock recording without
a USB data connection. Check playback on the goggles after stopping, then
identify the new file by before/after comparison. Record the model, build,
recording option, medium, file size, codec, duration and playback result.
For a menu build with local preset support, save a distinct picture slot,
close and reopen, reload, then
verify that only its six fields changed. Keep power-cycle retention as a
separate result.

## Version comparison and reproduction

Eight archived ZV300 versions (01.00.0112, 0200, 0300, 0400, 0500, 0600,
0900 and 1000) share byte-identical storage, recorder and both file naming
configurations. Within this set the only differing JSON value is the media
service's `modes.remote_playback.supportable`, false through 0600 and true
in 0900 and 1000. These files alone cannot identify a firmware version.

The archived Goggles 3 ZV902 1400 configuration agrees on storage and naming,
but enables 3D recording and disables the stream sink. This is an archive
comparison only. No live G3 was tested.

The historical comparison used `tools/media/compare_media_settings.py`,
a local comparator absent from this checkout. The flow index at `c27c543`
identified the following functions in that local copy.

- `describe(cfg)` (line 55) produced the card and G3 summaries.
- `compare(folders)` (line 85) compared firmware configurations.

To reproduce the method, compare SHA-256 digests of the five files per build first, then
compare parsed JSON for each mismatched file. Whitespace or key order can
change the digest without changing a value.

The menu logic can be tested independently with
`sh mods/mods/analog-menu/test_host.sh` from the repository root.

See also [recovery and backup evidence](../root-and-security/n3-recovery-evidence.md).
