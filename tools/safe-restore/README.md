# safe-restore — Verified Backup & Recovery for DJI Goggles N3 / G3 (E3T)

The goggles have **no recovery partition**, and the highest-risk brick vectors
are `mmcblk0boot0`/`boot1` (LK+TOS, 4 MiB outside GPT), `env` (A/B slot state,
UNR0-KV 16 MiB), and the `system`/`vendor` A/B slots (see
[bootchain-ab-and-recovery.md](../../findings/root-and-security/lk-boot-and-slot-fallback.md#boot-chain-overview)).
`safe_restore.py` provides (1) read-only, double-verified partition backups and
(2) multi-gated restores designed to prevent accidental bricks.

> **Status (2026-12-12, live N3 `fw 0900`):** full 26-target kit taken and
> verified; the live **write** path is proven end to end (`rehearse` on `panic`,
> plus 144 MiB `vendor` and 624 MiB `system` inactive-slot restores, all
> readback SHA-256 matches). The old `bs=4M`/`conv=fsync` commands never worked
> on this device — toybox `dd` needs a numeric `bs` and has `conv=` disabled.
> v2.0 uses `bs=1048576`, a separate `sync`, and the `dji_services` transport
> below (su cannot open block devices under enforcing).

## Usage (host PC, root ADB connected)

```bash
# 1. BACKUP — read-only, always safe to run
#    Full kit: all 24 GPT partitions + boot0/boot1 (≈7.4 GiB).
python3 tools/safe-restore/safe_restore.py backup --all --snapshot-live \
    --out ~/goggles-backup/n3-$(date +%Y%m%d)

#    Boot-critical only (≈1.95 GiB, skips rw-mounted data; fastest safe kit):
python3 tools/safe-restore/safe_restore.py backup --all --skip-mounted \
    --out ~/goggles-backup/n3-$(date +%Y%m%d)-boot

# 2. VERIFY — image integrity + completeness (add --live to compare device)
python3 tools/safe-restore/safe_restore.py verify ~/goggles-backup/n3-... --complete
python3 tools/safe-restore/safe_restore.py verify ~/goggles-backup/n3-... --live

# 3. REHEARSE — prove the write path on a non-critical partition (idempotent)
python3 tools/safe-restore/safe_restore.py rehearse ~/goggles-backup/n3-... --yes --auto

# 4. RESTORE — multi-gated partition write (dry-run unless --write is passed)
python3 tools/safe-restore/safe_restore.py restore ~/goggles-backup/n3-... \
    --partitions vendor --write --auto

# 5. SELFTEST — fully offline, no device required (exercises every gate)
python3 tools/safe-restore/safe_restore.py selftest

# 6. RESCUE-DIE — scripted BootROM -> LK rescue confirmation for Sparrow2
python3 tools/safe-restore/rescue_die.py --dry-run
```

A completed kit contains `<partition>.img`, `manifest.json` (device identity,
partition table, sizes, SHA-256, stability flags), `SHA256SUMS`, `RESTORE.md`
(exact commands + residual risk), and `backup.log`.

## What `--all` covers

24 GPT partitions (`gpt`, `env`, `panic`, `factory`, `cali`, `meta_raw`,
`scp`/`scp_2`, `tos`/`tos_2`, `normal`/`normal_2`, `system`/`system_2`,
`vendor`/`vendor_2`, `factory_raw`, `cali_raw1`, `cali_raw2`, `cache`,
`blackbox`, `userdata`, `upgrade`, `media`) **plus** `mmcblk0boot0` and
`mmcblk0boot1`. `mmcblk0rpmb` is never read or written (write-once hardware).

`--snapshot-live` makes the four rw-mounted data partitions (`cache`,
`blackbox`, `userdata`, `upgrade`) single-read, best-effort snapshots and marks
them `snapshot: true` in the manifest; `verify --live` skips those (they are not
byte-consistent by nature). Boot-critical partitions are always double-read.

## Known live drift (N3 `fw 0900`)

`dji_sdrs_agent`'s `sa_switch_multi_firmware` remounts `/vendor` **rw** at boot,
re-links the selected Sparrow2 multi-type firmware
(`/vendor/modem_firmware/sparrow2/<variant>/*`), copies NVRAM into
`/cali/sdr/nvram/`, then remounts `ro`. `vendor`, `vendor_2`, `cali` and
`cali_raw1` can therefore change after a backup. `backup` waits for the block
write-sector counters to settle (2 s quiet, 90 s cap) before reading a
boot-critical partition, and `verify --live` is the authoritative drift check.
Restoring the active `vendor_2` remains behind G5.

`cali_raw1`/`cali_raw2` are raw mirrors of `/cali` that the agent rewrites; they
are backed up but treated as volatile in `verify --live` (the authoritative
`/cali` filesystem is `cali`, and it is compared normally).

## Write transport (SELinux: `su` cannot open block devices)

On N3 `fw 0900` with SELinux enforcing, `u:r:su:s0` is **denied**
`block_device:blk_file write` — `dd` returns `Permission denied`, and
`setenforce`/`chmod` on the node are denied too. The one write that worked
earlier happened during the agent's transient permissive window.

The working transport is the proven `dji_blackbox` `19/31` RCE, which executes
`busybox dd` as `u:r:dji_services:s0`. `--auto` probes `su` and falls back to
this transport; `--via-services` forces it. Images are staged in unique
`/data/local/tmp` chunks (≤64 MiB, sized from `/data` free space) and written
with `dd bs=1048576 seek=<offset> conv=fsync`; the RCE handler can reply before
`system()` finishes, so a per-chunk marker file is polled as the completion
signal. Verified live on N3: 144 MiB inactive `vendor` and 624 MiB inactive
`system` both restore and read back to the manifest SHA-256.

`19/31` is **fw-0900-only** (the fw-1000 whitelist closes it). On fw 1000+ the
same `dji_services` exec must come from the `0x54/0x30` md-upgrade sink (or a
permissive window), which is not implemented here yet.

## Safety Gates (restore refuses unless ALL pass)

| Gate | Rule |
|---|---|
| G1 | `--write` is required (default is dry-run) |
| G2 | Image SHA-256 matches `manifest.json` |
| G3 | Image size equals live partition size |
| G4 | Partition exists on the device with matching size (SKU/model guard) |
| G5 | **Target is NOT the active running slot** (cmdline `slot_suffix`); `--allow-active-slot` overrides (brick risk) |
| G6 | `boot0`/`boot1` (LK+TOS) require `--allow-bootloader` |
| G7 | `env` (A/B slot state) requires `--allow-env` (corrupt `env` causes wrong slot/brick) |
| G8 | `rpmb` is always refused |
| G9 | Target must not be mounted `rw` |

After each write, the partition is read back and hashed against `manifest.json`;
on mismatch it retries once, and if verification still fails it prints
**`DO NOT REBOOT`**.

`boot0`/`boot1` writes toggle `/sys/block/mmcblk0boot*/force_ro` to `0` and
always restore it to `1`, even on failure.

## Recovery Paths from a Brick (scoped)

| Scenario | Recovery path | Status |
|---|---|---|
| **Sparrow2 die in bootloop / empty** | BootROM path is proven: `gpio0` pulse → `2ca3:0040` → `brload bootarea.img` (usbfs-only, `sdr/die-usb/die_probe`) → LK fastboot → stock `flash:modem-sparrow-*` (or `setprop dji.sdrs_agent_service 1`) | ✅ live-verified (`findings/sdr/sparrow2-architecture.md`) |
| **AP in bootloop after `system`/`vendor` write** | Switch to inactive slot: `EXT_CSD[179]` via `MMC_IOC_CMD` on main eMMC node + `env` slots (`env` write is SELinux domain-gated) | ⚠️ mechanism verified statically/live, not exercised as live rescue |
| **`boot0` OR `boot1` corrupt** | Restore from backup requires G6; if **both** `boot0` and `boot1` die, no recovery exists (BootROM rescue applies only to the Sparrow2 die, not the AP) | ⚠️ write path proven on `panic`; boot0/boot1 restore untested by design |
| **`env` corrupt** | UNR0-KV stores dual copies at `@0x0` and `@0x800000` (one copy may survive); otherwise G7 restore | ⚠️ partial |

## What Is NOT Covered

- `mmcblk0rpmb` — write-once hardware, always refused (G8).
- Filesystem-level repair (the kit is raw block images; no `e2fsck` integration).
- A consistent filesystem backup of rw data (`--snapshot-live` is a raw
  point-in-time read, not a journal-aware snapshot).
- Raw serial numbers / OTP are not stored; `manifest.json` keeps only hashes,
  partition names, sizes, and SHA-256 hashes.
