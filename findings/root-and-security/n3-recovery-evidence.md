# Goggles N3 recovery evidence and removable storage

12 December 2026 • ZV300 • OpenDJI baseline `cf924f2` with local host-tool changes

## Conclusions by claim

| Question | Evidence | Limit |
|---|---|---|
| Can the saved N3 kit be read? | Yes. Two host checks matched all 26 file sizes and SHA-256 values, 7,826,550,784 bytes in total. | Both checks used the same saved set and manifest. They do not prove source authenticity, current device state or successful boot. |
| Has a partition write been read back on the bench? | Earlier project record `33d27a2` reports a rehearsal and two inactive images verified on N3 0900. | No internal storage writes were performed in the current review. |
| Has an N3 with a failed application-processor boot returned to normal operation after recovery? | No complete case was identified in the project records reviewed. | A successful radio-subsystem recovery, successful hash comparison or recovered USB connection alone cannot establish this. |
| Has privileged ADB returned after a physical power cycle? | Previous [case 2](rescue-matrix.md) reports a successful N3 bench observation. The earlier N3 notes identify build 29024 for firmware 01.00.0900. | No new boot or privilege changes in this review. Consecutive-cycle reliability, independent devices and later firmware remain unverified. |
| Can a desktop write ordinary files to the card through the N3? | Yes, on one USB-exported exFAT volume. JSON and a data file survived unmount and remount. | This addresses host file I/O. It does not show whether an on-device app can open the same files or whether custom firmware is supported. |

## Saved kit

The kit was created with tool 2.0 on a ZV300, build 29024. The checks were an independent streaming hash and size comparison, then the updated verifier with full coverage required. The manifest remained byte-identical. File contents, identifying strings and per-image digests stay out of this note.

| Scope | Target count | Interpretation |
|---|---:|---|
| Default | 15 | Selected small images |
| Recovery | 21 | All non-data targets |
| All | 26 | Recovery set plus five single-read data snapshots in this kit |

A live data snapshot may span multiple moments. Matching its saved hash does not establish a consistent filesystem state. A legacy manifest cannot establish whether a previous refresh was interrupted. The [backup guide](../../tools/safe-restore/README.md) defines status and coverage for new runs.

## Media experiment

The host associated the removable volume with its DJI Goggles N3 USB parent. A separate card reader was excluded. The exported volume was exFAT, 63,864,537,088 bytes. Its media folders were visible on a read-only mount. No existing media file was used as a fixture.

1. Created a unique temporary folder. Wrote a synthetic JSON profile and 1,048,593 random bytes with file synchronization.
2. Left a deliberately partial replacement in staging and checked that the original profile was intact. This simulated an incomplete write without cutting power.
3. Replaced the profile with a complete second revision. Checked sizes and SHA-256 immediately, then again after a normal host unmount and remount of the same volume.
4. Removed only the test files and test directory. A final read-only remount showed the same set of root directory names. The host unmounted the volume.

A host remount is different from a physical unplug or power loss. The result is one observation. The [DJI manual, §5.4](https://dl.djicdn.com/downloads/DJI_Goggles_N3/DJI_Goggles_N3_User_Manual_en.pdf#page=20) describes footage storage and export. The [product specifications](https://www.dji.com/global/goggles-n3/specs) list cards up to 512 GB. Neither establishes third-party software permissions.

For future profiles, limit the format to versioned, non-executable settings. An absent, truncated or unsupported profile should leave the last valid settings unchanged. Keep recordings separate from application data. A future test must identify the actual application and check its own permitted storage interface separately from host access.

## Historical host checks

The original run used local helpers including `tools/safe-restore/test_backup_integrity.py`
and `tools/safe-restore/media_roundtrip.py`. They are absent from this checkout. The following
observations document that session only.

All 16 integrity tests and the existing offline self-test passed on Linux with Python 3.14.10. Tests cover partial and empty runs, an interrupted copy, failed snapshot reads, stale local reuse, legacy manifests, corruption, missing images, selected coverage and ordinary file replacement.

The flow index at `c27c543` recorded the following test identifiers in
`test_backup_integrity.py`. The line numbers refer to the original local
copy. The test names document intended checks, not independently reproduced results.

| Original line | Test |
|---|---|
| 52 | `test_partial_selection_is_incomplete` |
| 74 | `test_explicit_empty_selection_is_invalid` |
| 82 | `test_lost_source_during_comparison` |
| 88 | `test_local_and_source_divergence_are_distinct` |

The original index also cited `roundtrip(parent: Path, reopen=None) -> dict`
at line 16 of `media_roundtrip.py`.

`media_roundtrip.py` accepts one existing writable directory. Its CLI runs the immediate test in a disposable subdirectory. It does not mount, format or discover devices. The bench harness supplied the optional remount callback separately. A failed remount can leave the temporary test directory in place to avoid removing files on an unconfirmed medium.

## Record for future runs

Use one row per independent attempt. Keep two references to the same event under the same run ID. Use unknown for an unobserved state.

| Run ID | Model / build | Starting symptom | Host sees USB | Display and buttons | Power state | ADB observed | Backup scope | Local integrity | Source comparison | Normal operation after restart |
|---|---|---|---|---|---|---|---|---|---|---|
| KIT-20261212 | ZV300 / 29024 | Saved files only | n/a | n/a | n/a | n/a | 26 / 26 | Pass | Unknown | Unknown |
| SD-20261212 | N3 / build unknown | Normal USB media export | Yes | Unknown | Powered | Unknown | n/a | Test files pass | After remount | Unknown |

For a recovery claim, record the initial failure, which functions remained available, the repair event and the observed return to normal operation. Verify a fresh normal start and the affected user-facing function before closing the case. Loss of USB alone is ambiguous because inactivity and power-off were also observed in prior N3 sessions.
