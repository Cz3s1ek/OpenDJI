# N3 — Next RW Goals: OTA Survival & `/vendor`/UI Mods (plan, not executed)

**Status:** ⚠️ read-only analysis + proposed plan, 2026-12-12. Nothing in this
document has been executed on hardware beyond the read-only checks cited. The
recovery kit is `~/goggles-backup/n3-<date>-full` (26 targets, live-verified);
see [`rescue-matrix.md`](rescue-matrix.md) and
[`tools/safe-restore/README.md`](../../tools/safe-restore/README.md).

---

## A. Does the `sys_perf` perma-root survive an OTA (0900 → 1000/1100)?

**Evidence from this unit's own kit:** the inactive slot_1 already carries a
complete fw-1000 generation — `system.img` build `32056` (`ro.build.date`
"Tue Jun 9 03:30:37 CST 2026"), `boot0.img` = fw-1000 LK bit-exact to the OTA
`bootarea.img`, and `env` has `slot_1.status_bootable=1` with the fw-1000
`system_new_sha1` (`cdf32dc3…`, matching `update-engine-repair.md` §7.1).
Booting slot_1 therefore rehearses the post-OTA state without flashing.

| Surface | OTA effect | Evidence |
|---|---|---|
| `/data` (p22) | **survives** (contents untouched) | `update-engine-repair.md` §2.2 step 4; `--wipe_data` is explicit, not normal OTA |
| `/blackbox` (p21) | **survives** (partition + contents; OTA adds files, removes none of ours) | `n3-permaroot-hunt.md` §4 |
| `/cache` (p20) | partition survives, contents churn | `bootarea.img`, `/cache/recovery/*`, `upcenter_unsign_name` |
| `env` (p2) | partition survives, contents rewritten (slot/status/sha1/counters) | `update-engine-repair.md` §2.2 |
| `system`/`vendor` slots | both converge to the new build | §2.2 step 4 + `REBOOT_B` row |
| `boot0`/`boot1` | both end up new-generation | `lk-boot-and-slot-fallback.md` §3.4 |

**`sys_perf_monitor` is byte-identical 0900↔1000** (`85bd05f0…` in both
`system.img` and `system_2.img`), as are `sys_perf_common.conf`,
`init.e3t.usb.rc`, `setup_usb.sh`, and `prop.default` (except
`ro.bootimage.build.*`). The service starts unconditionally and the hook dirs +
payload live on the two OTA-proof partitions → **the hook should run on 1000
exactly as on 0900.**

**What breaks on 1000:** `19/31` (`dji_blackbox` whitelist at parse *and* async
gates), and therefore the host re-arm path and `safe_restore --auto`'s
`dji_services` transport. The replacement (`0x54/0x30`) is self-host and
unreachable today (`n3-permaroot-hunt.md` §7). **1100 is a separate profile**
(`UFIE`-encrypted, not diffable; issue #1's `e8` means the handler is alive but
the id map differs).

### Proposed plan (ranked)

1. **Freeze baseline (read-only):** `n3_rescue.py detect`; full kit; record
   `unrd`, `cmdline`, `EXT_CSD`, hook counts, `sha256sum /data/dji/*.sh`; arm
   `tools/keep_awake.sh` + `/data/sysmode/ac103_disable_shutdown`.
2. **Make the chain self-sufficient before any OTA:** copy
   `boot-adb.sh`/`usb_adb.sh` to `/blackbox/system/odji/` and re-arm the 16 hook
   files to point there (one-line change in `boot-adb.sh`'s `rearm()`); add a
   self-heal copy back to `/data/dji/`. Clean the `sys_perf` band to exactly 4
   real hooks per dir (remove escaped `ktop.log.*\\;` duplicates and stray
   tarballs — they can move the compressor window off the hooks).
3. **Plant the dormant `md_upgrade.zip`** as second-sink insurance
   (`n3-permaroot-hunt.md` §1); verify layout only, never fire blindly.
4. **Rehearse 1000 live:** flip to slot_1 + boot0, power-cycle, measure build
   `32056`, new `perma.log` boot_id, hook counts, `19/31` → `e8` not `0x00`,
   id map. Then flip back. Medium-high risk; slot_1 is the previously
   abandoned 1000 slot.
5. **OTA runbook:** after each of the 2–3 OTA reboots check
   `tail -5 /data/dji/perma.log` for a new boot_id. If root is missing on 1000,
   do **not** try `19/31`; power-cycle first, then fall back to the Assistant
   0900 downgrade (`antirollback=0`/`enforce=0`).

---

## B. `/vendor` / UI mod path

The December 8 inventory found a single library in `/vendor/lib64/` and
no direct vendor dependency in `dji_glasses`. The [updated evidence review](n3-root-and-persistence.md#3-vendor-so-dt_needed-carrier-survey-2026-12-08)
records two later external reports on build 29024. Keep the original file
inventory and local boot observations separate from those reports. Treat
vendor integrity, recovery and uninstall behavior as independent checks.
The radio service also changes the vendor mount during firmware selection.

### Best first RW test: `mod_sounds.so` (marker-gated)

- Payload: PLT interposition of `buzzer_play`/`gs_buzzer_playback`;
  `sounds.mode=ui` mutes the ten navigation sounds, warnings still audible.
- `health=0` by construction (no display-hook), so it cannot reproduce the
  `health=1 && frames==0` trip that produced the current `DISABLED`.
- Steps: `vendor_push.py --probe` → additive flat-file push to
  `/vendor/mod_sounds.so` → write `/data/local/tmp/odji/{mods.enabled,
  preload.list,sounds.mode}` → reset `state` → remove `DISABLED` → relaunch
  `dji_glasses` with the proven `LD_PRELOAD` harness → verify `loader.log`
  `mod loaded` + silent menu + warning still audible.
- **Do not** put `display-hook` in `preload.list` without a marker; do not
  replace stock `/vendor` files, `mkdir` in `/vendor`, or leave `/vendor` rw.
- Rollback: `touch /data/local/tmp/odji/DISABLED` + stock UI; the `.so` is inert
  without the marker/preload entry. Deletion is the manual rw → `19/31` `rm` →
  ro dance (`vendor_push.py` has no `--rm`).

Ranked alternatives: (2) menu-inject native row (medium-high: fw-specific
vtable/GOT patch, never live-verified); (3) `sdr-view`/analog overlay (highest
value, highest risk; the display-hook health producer is the plausible cause of
the `DISABLED` trip).

---

## Immediate preconditions (both plans)

`n3_rescue.py detect` → `HEALTHY-ROOT`; `safe_restore.py verify --complete
--live` current; `rearm --yes` + `verify`; optional `rehearse --auto` on
`panic`; capture the exact pre-test `/vendor`/`/data/local/tmp/odji` state.
Never `setprop dji.system_service 0`, never the wms `0x1b` factory event, never
`route_control` on a live USB session (it can drop RNDIS/adb and hang the
gadget — `n3-permaroot-hunt.md` §7).
