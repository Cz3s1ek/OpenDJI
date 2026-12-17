# Goggles 2 media evidence

On 12 December 2026 the connected Goggles 2 reported product `e3t_zv900`,
Android 9 and incremental build `19109`. The user-facing firmware version
was not measured. Keep it separate from Android's internal build number.

The [machine-readable snapshot](evidence/g2-19109.json) contains selected
media settings, a comparison with ZV300 0900, and five SHA-256 digests.
Each digest matched an independent hash computed on the device. The
observation used the existing ADB connection, matched to the physical DJI
USB device. No settings, mounts, services or media files were changed.
No flight recordings or identifiers were collected.

## Which storage is which?

| Medium | Logical index | Root | Media configuration | ADB observation |
|---|---|---|---|---|
| microSD | INTERNAL | `/mnt/media_rw/sdcard0` | Master, visible, speed check on | No exact mount reported |
| Built-in eMMC | EXTERNAL0 | `/mnt/media_rw/emulated` | Hidden, speed check off | 294,656 KiB (287.75 MiB) |

The card path was not confirmed as a mounted volume in this session. This
does not determine card presence, the recorder's own view, or app write access.
The size is the observed filesystem size, not the total capacity of the eMMC.
A null size in the snapshot means no exact mount result was available.

## Recording and playback

DJI specifies MOV recording, MP4/MOV playback and microSD up to 256 GB for
[DJI Goggles 2, model RCDS18](https://www.dji.com/support/product/goggles-2).
The stock [user manual, pp. 30–35](https://dl.djicdn.com/downloads/DJI_Goggles_2/User_Manual/20230428/DJI_Goggles_2_User_Manual_v1.0_en.pdf#page=30)
describes the recording controls, the Album view, and camera settings.

The default sink in the measured file is `container_muxer.mp4`. Its name
alone does not settle the final extension or container of an actual clip.
The configured video pipe uses H.264 and a nominal 50 fps at 30 Mbit/s.
No clip was created, opened or decoded in this observation.

The background sink is enabled with `container_muxer.ldremux` and a raw
Duration value of 30. The configuration supplies no unit for this value.
The absence of MediaRecorderList and RecStreamSink must not be interpreted
as proof that all the corresponding features are disabled.

The DCF rule specifies a starting directory number of 100, a MEDIA suffix,
directory numbers 100–999, and the DJI_ prefix. An actual album directory
and filename still need confirmation.

## Media service

The file contains ten module entries. Six have loadable set to true, two
have it set to false and two use a separate supportable flag. These are
declared capabilities. There was no live process or interface inventory.

The default mode is liveview. The supported list also contains wifi_sink,
local_playback, simulator and dmp. Remote playback is explicitly false.
This differs from an omitted property, whose value remains unknown.

## Comparison with N3

Compared with the [N3 build 29024 reference](../firmware/n3-on-device-storage.md), one
of the five files is byte-identical. The other four have the following
parsed differences. Units for reserved and pool size remain unspecified.

| File | Goggles 2 build 19109 | N3 build 29024 |
|---|---|---|
| media_storage_conf.json | eMMC reserved 51200 | eMMC reserved 10240 |
| recorder_cfg.json | MemoryPoolSize 40, no recorder list or stream sink entry | MemoryPoolSize 6, both entries present |
| media_file2.json | Two policy fields absent | do_file_recover true, only_dji_products false |
| media_file2_setting.json | Same SHA-256 | Same SHA-256 |
| dji_media_service.json | 10 modules, no mdc_server entry, remote playback false | 11 modules, mdc_server marked non-loadable, remote playback true |

The original comparison listed all changed JSON paths, including mode configuration.
The flow index at `c27c543` cited `differences(a, b, where="")` at line 20
of `tools/media/compare_media_settings.py`. That local helper is absent from this checkout.
The snapshot records the paths without distributing device configuration files.

## Unresolved checks

A short reference recording made with the stock UI on a supported pairing
would settle which file is produced. Check that the clip plays in Album and
record its extension, container, codec, duration and destination. Treat
OpenDJI writes, retention after restart and recovery as separate claims.
