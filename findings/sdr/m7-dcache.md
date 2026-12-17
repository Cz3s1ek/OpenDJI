# D-cache for the M7 phase packer: mechanism, ring placement, bench plan

Port of the Tinkerglass D-cache technique into our AP hook, done offline: no hardware, no
adb, no network.  Everything below is either **read from source/images we have**
(`[static]`), **measured earlier on our own hardware** (`[measured]`, with the memo it
came from), **measured by them** (`[theirs]`), or **inferred** (`[inference]`).

Analysed tree: this worktree, rebased onto `origin/main` `841563d` (the first version of
this memo sat on `028f98b`; the brief named `1dc9a8b`, which is an ancestor of `841563d`).

Their code is read from the local checkouts `~/Projekt/Tinkerglass-PR125` and
`~/Projekt/Tinkerglass-upstream` (`mods/analog/hook/hook.c`).  Nothing is
copied; the technique is re-implemented in our own code.

---

## 0. The short version

1. **The ring is moved and the mechanism is ported.**  The streaming ring now lives in the
   quiet 512 KiB at `0x73340000` (`-DODJI_RING_QUIET=0` restores the old base), and that
   is **on by default** because the old placement overlapped stock's live I/Q DMA.  The
   D-cache itself is still **default-off**: `sdr/m7_cache.h` maps the same window
   write-back cacheable in MPU R13, invalidates, enables `CCR.DC`, maintains by set/way,
   and cleans + disables + drops the region on exit.  `run_iq_demod_s8` uses it when the
   hook is built `-DODJI_M7_DCACHE=1` **and** the command sets bit 25 of its `a3` word.
   With both switches off the built `s2_ap_hook.bin` / `s2_ap_hook_g3.bin` are
   **byte-identical** to `841563d` (`dd55b18…` / `951121b…`).
2. **The ring could not be cached where it was.**  The old 1.875 MiB ring at
   `0x731d8000` crossed three of stock's named SHARERAM buffers and two live stock I/Q
   blocks.  Caching it as-is reproduces exactly the artefacts the third party reported.
3. **The ring-placement answer is better than expected on N3 0900 and empty on G3 1400.**
   On N3 the stock AP's own partition table plus two independent code paths bound the
   stock I/Q pool to `0x73200000..0x7333ffff`; the 512 KiB at
   `0x73340000..0x733bffff` is addressed by nothing we can find.  On G3 1400 we have no
   plaintext M7 image at all, so the ring stays where it is and **the cache must not be
   enabled there**; the code refuses at run time.
4. **The window is 4 subframes, which is 4 ms at `bw=4`, not 2 ms.**  One subframe is
   122,880 B = 15,360 sample pairs × 8 B, and at `bw=4` two lanes deliver
   **122,880 B/ms**, so 4 subframes = 491,520 B = **4.000 ms** (2.000 ms at `bw=5`,
   245,760 B/ms).  The earlier version of this memo quoted the `bw=5` rate against `bw=4`.
   Four is the largest whole-subframe ring that still leaves a 32 KiB frame buffer inside
   the 512 KiB window.
5. **The model test proves the sequence, not the hardware.** Ten checks on a simulated
   8 KiB 4-way cache + 16-region MPU, including the window's exact first and last byte and
   the ring arithmetic; it has teeth (deliberate mutations each make it fail).  It cannot
   tell you anything about AXI behaviour, timing, or what the radio's own tasks do while
   `CCR.DC` is on.
6. **The window is quiet at run time — measured on the N3 (2026-12-12).**
   `sdr/quiet_window_probe.py` sampled the window, stock's `HARQRAM0` (positive control)
   and the old ring bottom (negative control) through `CMD_READ_MEM`: **0** changed bytes
   in the quiet window, **9,918,554** in `HARQRAM0` across 29 of 30 sample pairs, **0** in
   the negative control.  Verdict: `CONFIRMED`, the 512 KiB at `0x73340000` is safe.  The
   probe needs no new firmware, writes nothing, and its verdict logic is covered by a
   `--selftest` that CI runs.  Details in §2.3.

---

## 1. What was implemented

| File | What |
|---|---|
| `sdr/m7_cache.h` | Header-only, no libc, no hardware dependency: MPU region planner (power-of-two region + sub-region disable mask), RASR encoder, `m7c_on` / `m7c_off`, whole-cache maintenance by set/way, span clean/invalidate, the target/range gate, and the two cacheability interlocks (overlap, and core-wide). |
| `sdr/s2_ap_hook.c` | One ring-placement block (`ODJI_RING_QUIET`, default 1) that every streaming consumer uses; `#include "m7_cache.h"` under `ODJI_M7_DCACHE`; a `struct m7_cache_hw` over `REG32` + `cpsid i`; `run_iq_demod_s8` takes the cached path when `a3` bit 25 is set; `CMD_RESTORE_DIGITAL` calls `m7c_off` as a safety net. Compile-time checks tie the ring + frame buffer to the window `m7_cache.h` allows. |
| `sdr/test_m7_cache.c` | Host test: simulated memory, cache, MPU, DMA master; exact window boundaries and the ring arithmetic. |
| `sdr/quiet_window_probe.py` | Bench probe: samples the window, stock's `HARQRAM0` (positive control) and the old ring bottom (negative control) through `CMD_READ_MEM`. `--selftest` covers the verdict logic. |
| `sdr/build.sh` | Runs both host tests. |
| `sdr/s2_usb3_ctl.c` | `demods8 … --dcache` sets `a3` bit 25 and reports a refusal instead of a short read. |
| `.github/workflows/test.yml` | Runs the probe selftest in CI. |

### 1.1 The two switches

```c
#ifndef ODJI_RING_QUIET   /* ring placement: default ON, it is a correctness fix */
#define ODJI_RING_QUIET 1
#endif
#ifndef ODJI_M7_DCACHE    /* the cache itself: default OFF */
#define ODJI_M7_DCACHE 0
#endif
```

* Both off (`-DODJI_RING_QUIET=0`, cache off): `sha256sum s2_ap_hook.bin` is
  `dd55b187…f2fe6e` and `s2_ap_hook_g3.bin` is `951121bf…c3d5128d`, i.e. byte-identical
  to `841563d`.  Verified by building the base hook from `git show 841563d:sdr/…`.
* Ring move on, cache off (the default build): N3 image changes (the ring constants are
  in it); the G3 images stay byte-identical because `ODJI_RING_QUIET` is forced to 0 on
  both G3 targets — the window is unverified there.
* Cache on: `+855 B` of text on N3 (8621 → 9476 B of the 24 KiB ITCM slot), entry still at
  `0x00051000`, `arm-none-eabi-nm -u` empty on all three targets (libgcc-free).
* Even with the cache switch on, the old path is what an unmodified host gets: the cached
  path needs bit 25 of `a3`, which only `demods8 --dcache` sets.

### 1.2 The sequence

`m7c_on` (all under `cpsid i`):

1. `m7c_range_ok(target, base, len)` — the window must lie inside a range our own static
   analysis found free of stock references, and must be expressible exactly (§1.3).
2. `m7c_overlap_cacheable(base, len)` — walk all 16 MPU regions; if any enabled region
   other than R13 is Normal-cacheable **and overlaps the window**, refuse with
   `M7C_ERR_OVERLAP`.  This is the hazard the task names: that memory would be cached
   behind the back of whatever DMA owns it.  A region with sub-regions disabled is
   treated as fully overlapping (conservative).
3. `m7c_stock_cacheable()` — walk all 16 MPU regions; if **any** enabled region other than
   R13 is Normal-cacheable (`TEX∈{0,1}` and `C=1`), refuse with
   `M7C_ERR_STOCK_CACHEABLE`.  `CCR.DC` is a core-wide switch: a cacheable stock region
   anywhere would start allocating lines for memory stock hands to a DMA, which stock has
   no reason to clean.  Returns the region number so the hook can log it
   (`[ODJI-AP] dcache refused rc=-4 stockR=5`).
4. `RNR=13`, `RBAR = region_base | VALID | 13`, `RASR = XN|AP=3|TEX=001|C=1|B=1|SRD|SIZE|EN`,
   `dsb; isb`.
5. If `CCR.DC` is clear: **invalidate the whole cache by set/way (`DCISW`), then set
   `CCR.DC`**, `dsb; isb`.  Invalidate *before* enable because the contents of a disabled
   D-cache are architecturally undefined — a stale valid line must not be able to answer a
   read of memory the DMA has overwritten.

`m7c_off` (also under `cpsid i`): **clean+invalidate the whole cache (`DCCISW`) while still
enabled**, clear `CCR.DC`, `dsb; isb`, then `RASR[13]=0` and `RNR=12`.  Cleaning before
disabling means no dirty line can be stranded in a cache that is about to stop being
coherent.

Per frame, while the cache is on: `m7c_invalidate_all` (invalidate only — this core never
writes the ring, so there is nothing to write back) immediately before the ring reads, and
`m7c_clean_span` on the frame buffer immediately before `usb_send_all`.

Whole-cache maintenance reads `CCSIDR` at run time (sets = `[27:13]`, ways = `[12:3]`), so
it is 256 register writes on this part (64 sets × 4 ways, 8 KiB, 32-byte lines) and does
not hard-code the geometry.

### 1.3 Why the window is a planned region, not their constant

Their region is

```c
REG32(MPU_RBAR) = 0x73200000u | 0x10u | 13u;
REG32(MPU_RASR) = on ? 0x130b8729u : 0u;
```

`0x130b8729` decodes to 2 MiB at `0x73200000` with **SRD = 0x87**, i.e. sub-regions 0, 1, 2
and 7 disabled, so the cacheable span is `0x73260000..0x7337ffff`.  Their ring is
`0x732f0000..0x733a4000` (`PK_RING_BASE`, 6 × 122,880 B) and their frame buffer is
`0x733a4000..0x733b4000` (`PK_OUT_CACHED`).  So on their own branch **the last 144 KiB of
the ring and the whole frame buffer are outside the cached region**, despite the comment
that says the frame buffer is "inside R13".  Their quoted 12.4 cycles/sample at `bw=4`
was therefore measured with 80 % of the ring cached and the output buffer uncached.

That is a live inconsistency in their tree, not something to copy.  Our planner instead
derives the region from the window:

```
window 0x73340000..0x733bffff (512 KiB)
  -> region 0x73300000, 1 MiB, SRD = 0xc3  (sub-regions 0,1,6,7 off)
  -> RASR 0x130bc327
```

Every enabled sub-region is inside the quiet window and every stock structure below
(`0x73300000..0x7333ffff`) and above (`0x733c0000..0x733fffff`) falls through to the
non-cacheable R12.  Over-coverage is the thing that kills a cached ring, so the plan is
exact or `m7c_on` refuses.

---

## 2. Ring placement: the actual question

### 2.1 Method

Three independent sources, all offline:

1. **The stock AP's own SHARERAM partition table**, found in the AP DTCM dump
   `opendji-archive/artifacts/sparrow2-plaintext/ap_data_20000000.bin` at `0x20001470`.
   Entries are 24 bytes `{name[8], base, size, attr, pad}`.
2. **Constants that code actually loads from a literal pool** in the plaintext N3 0900
   images (`ap_bllk.bin`, `l1c_bllk.bin`, `cp_bllk.bin`, `dsp_bllk.bin`).  A plain byte
   scan produces many false positives (ASCII `"s2:…"`, and values that straddle two
   Thumb instructions), so the scan was inverted: decode every `LDR Rd,[pc,#imm]`, read the
   word it points at, keep the ones inside `0x73000000..0x733fffff`.  The scanner is
   `sdr/tools/shareram_refs.py` (`pool` mode; `bytes` mode is the raw scan).
3. **The code around the interesting constants**, disassembled with
   `arm-none-eabi-objdump -b binary -marm -M force-thumb`.

### 2.2 N3 0900 — established

**The stock AP thinks the whole 4 MiB aperture is partitioned into named buffers** `[static]`:

| name | base | size | note |
|---|---|---|---|
| `CPIOT` | `0x73000000` | `0x80000` | 512 KiB; `0x73080000..0x730fffff` is not in the table |
| `SHARERAM` | `0x73100000` | `0x100000` | contains `shminfo` at `0x731b6850` |
| `HARQRAM0` | `0x73200000` | `0x100000` | 1 MiB |
| `HARQRAM1` | `0x73300000` | `0x100000` | 1 MiB |

**Stock's I/Q pool is `0x73200000..0x7333ffff`** — two independent bounds agree:

* L1C programs **four descriptors 122,880 B apart** (`add r3, r2, r3, lsl #13` with
  `r3 = 15*i`, then `lsr #2` to store a word address) from `base` = `0x73200000` or the
  alternate `0x73280000` (`l1c_bllk` `0x712168d0` and `0x71216c78`; the loop is at
  `0x71216942`).  Four descriptors at that stride span `0x78000`, so the two blocks are
  `0x73200000..0x73277fff` and `0x73280000..0x732f7fff` — exactly the range the third
  party measured stock writing with their capture stopped, and exactly doubled at 20 MHz
  (`8 × 245,760 B` → `0x73200000..0x732effff`), which is what they measured too.
* L1C walks a **32-byte-entry list at `0x73200000`** and compares the entry field against
  **`0x73340000`** as the end (`l1c_bllk` `0x7121b330..0x7121b36c`), and the AP has a
  bounded copy `memcpy` into `[0x73200000, 0x73340000)` that logs
  `"ERROR:im read %u-%u error"` (`ap_bllk` `0x30a34`, bounds check at `0x30a44..0x30a48`).
  Two different cores, same upper bound.

**What else is inside the aperture** `[static]`, by loaded constant:
`0x73002800/0x73005000/0x7307f400` (both cores), `0x73100000`, `0x73112100`,
`0x73140000`, `0x7319xxxx`–`0x731bxxxx` (L1C mailbox/shared structs, `0x731b6850` ×22),
`0x731d0000..0x731d7fff` (L1C's own structures, ~20 pointers, ending just below our ring
base), `0x733c6000`/`0x733c9610` (CP), `0x733e0000..0x733f4800` (DSP).

**Therefore, on N3 0900:**

* `0x731d8000..0x733b8000` — the ring we used to ship — is **not** a stock buffer.  It
  is an arbitrary 1.875 MiB window that starts 160 KiB below `HARQRAM0`, runs through all
  of `HARQRAM0`, and ends 736 KiB into `HARQRAM1`.  The first 160 KiB is inside
  `SHARERAM`, the next 1 MiB is `HARQRAM0` (stock's live I/Q pool), and the last 736 KiB
  is the bottom of `HARQRAM1` — whose first 256 KiB is stock's `im read` target and whose
  top 256 KiB holds CP's `0x733c6000` and the DSP's buffers.
* The only 512 KiB in the aperture that **no stock image addresses** is
  `0x73340000..0x733bffff`: above the `im read` bound and the L1C list terminator
  (`0x73340000`), below CP's `0x733c6000`, far below the DSP's `0x733e0000`.
* `0x731d8000` is where the **dump engine** is expected to write (`shminfo` at
  `0x731b6850` holds `{1, 0x731d8000, 0x1e8000, …}`), so the *dump* destination is
  stock's own choice — but the two `HARQRAM0` blocks are written by a different engine
  and keep running whether or not we are capturing.

**What moved, and what did not.**  The placement block in `sdr/s2_ap_hook.c` now owns one
base and one ring length, and every streaming consumer derives from it:

| Consumer | Command | Ring before | Ring now | Why |
|---|---|---|---|---|
| `run_iq_demod_s8` | `CMD_IQ_DEMOD_S8` | 16 subframes (16 ms) | 4 subframes + 32 KiB frame buffer | the packer's discriminator needs whole subframes; this is the path the cache is for |
| `run_iq_stream_i8` | `CMD_IQ_STREAM_I8` | 16 subframes | 4 subframes | same DMA, same stock overlap |
| `run_iq_stream_raw` | `CMD_IQ_STREAM_RAW` | 1.5 MiB (12.8 subframes) | 4 subframes | zero-copy needs 64-byte slices; 0x78000 is one |
| `run_iq_capture` | `CMD_IQ_CAPTURE`, `ALIGN`, `ARM_ONLY`, tune probe | 1.95 MiB (16 ms) | **unchanged at `0x731d8000`** | the analog decoder wants 16 ms and no 1.9 MiB window in the aperture is quiet |

The one-shot snapshot path is the remaining overlap, and it is the path the default
`HOST_I16` analog route uses.  Moving it would cut the decoder's window from 16 ms to
4 ms, which is a decode regression, not a correctness fix; so it stays, and the bench
probe measures whether stock is actually writing through it.

### 2.3 N3 0900 — measured 2026-12-12

The probe ran on the N3 with the AP hook loaded (`za530_lite`,
`POST-SDRS_AGENT USB 3.0 PING OK`), 30 samples at 100 ms:

| Region | Bytes | Changed | Sample pairs |
|---|---:|---:|---:|
| `0x73340000..0x733bffff` (quiet window) | 524,288 | **0** | 0 |
| `0x73200000..0x73277fff` (`HARQRAM0`, positive control) | 491,520 | **9,918,554** | 29 |
| `0x731d8000..0x731fffff` (old ring bottom, negative control) | 131,072 | 0 | 0 |

**CONFIRMED**: the quiet window held while stock's `HARQRAM0` kept moving.  Two
questions closed at once — the 512 KiB at `0x73340000` is safe to use as the ring /
cache window, and stock's two live I/Q blocks are written continuously while the hook
runs.  (The positive control also means the default 16 ms `CMD_IQ_CAPTURE` path, which
still lives in `HARQRAM0`, is exposed to those writes; that is the next thing to
measure, not this probe.)

Still not established:

* **Whether the dump engine tolerates a non-`shminfo` base.**  We program `+0x2c`
  ourselves already (`0x731d8000`), so re-pointing it is the same register write, but no
  capture has ever been taken at `0x73340000`.
* **What a 4-subframe ring costs the packer.**  Their measurement says a non-integral ring
  costs ~5 % and a glitch per lap; we stay integral.  But the loop's lap guard keeps only
  `ring_len / 4` of fresh data when the reader falls behind, so a 4-subframe ring gives
  1 ms of contiguous phase per iteration instead of 4 ms on the old 16-subframe ring.
  With the cache on (≈15.36 MB/s of phase) the reader keeps up and the duty recovers;
  uncached it drops more often.  That trade is measurable in step 2, not offline.

### 2.4 G3 1400 — nothing established

The G3 M7 images in the archive (`opendji-archive/artifacts/g3-1400/sparrow2/{ap,l1c,cp,dsp}.img`,
also under `zv300-0900/…`, `sdr-research/sparrow2-fw/…`) are all the DJI container
`"IM*H" … PRAK/TBIE`, i.e. **encrypted**; they are decrypted in the boot chain on-device
(`sdr/s2_ap_bringup.py` stages `ap.img` "decrypted @ 0x400" via the device).  There is no
plaintext G3 L1C/CP/DSP anywhere in the archive.

So for G3 1400 the only facts are the live-verified symbol addresses
(`findings/root-and-security/g3-root-and-comparison.md` §2): `L1C_DUMP_BASE_PTR`
`0x71202780`, `L1C_RXDFE_DUMP_CTL` `0x71203634`, `IQ_DUMP_DST` `0x731d8000`, MPU `R12`
with `n_used=12`.  The layout differs from N3 (different offsets), so **the N3 block
addresses must not be assumed**, and the G3 1600 numbers in
`tinkerglass-4ant-20mhz.md` are another unit and another firmware.

**Conclusion for G3 1400: do not enable, and do not move the ring.**  `ODJI_RING_QUIET` is
forced to 0 on both G3 targets (a hard override, not a default), so the G3 images are
byte-identical to `841563d`.  `m7c_range_ok` returns `M7C_ERR_RANGE` for every window on
`M7C_TARGET_G3_1400` and `M7C_TARGET_G3_1600`, so the hook answers `0xe0000005` and leaves
the uncached path in place.  That is deliberate: the safe answer without a plaintext image
is "no".

---

## 3. Why caching the old ring would have corrupted the picture

With the cache on and the region covering `0x73200000`, stock keeps writing that memory
through its own non-cacheable mapping while our core holds lines for it.  Two failures:

1. **Stale reads.**  A line filled before stock's write keeps answering with the old data
   until it is invalidated.  In the packer that is not noise: it is *valid I/Q from an
   earlier millisecond*, so the phase stream stays plausible and the picture freezes or
   tears in 32-byte steps.  This is exactly the third party's "16 times too loud, torn
   lines every 4 ms, gain pulled down".
2. **No writeback hazard for the ring** (we never write it) **but one for the frame
   buffer**: a dirty line in a window stock also writes would be evicted over stock's
   fresh data.  Our frame buffer lives in the quiet window, so this cannot happen by
   construction — but it is why the window and the frame buffer must be planned together
   rather than "somewhere in the ring".

The per-frame `DCISW` bounds failure 1 to one frame; it does not remove it, because the
invalidate happens before the read and stock can write between them.

---

## 4. Bench plan

Prerequisite: a hook built with `-DODJI_M7_DCACHE=1` staged on the device, and the
existing bring-up.  All commands are offline-typed but require the unit; nothing here has
been run.

### Step 0 — baseline, and the refusal must be visible

```sh
s2_usb3_ctl ping                     # hook alive; after a capture dump_dst=0x73340000
s2_usb3_ctl demods8 0x40000 0x04 0   # 8 runs; record MB/s and signal_db
s2_usb3_ctl demods8 0x40000 0x04 0 --dcache   # expect 0xe0000005 if the window is refused
```

If step 0's last line prints `hook refused the D-cache window (0xe0000005)`, the gate is
working; if it prints a rate, the build is wrong.  `ping`'s `dump_dst` reads the engine's
`+0x2c`, so after any streaming command it reports the new base — a quick way to confirm
the image is the moved-ring one.

### Step 1 — is the window actually quiet? (no cache, this is the decisive one)

`sdr/quiet_window_probe.py` reads three windows through `CMD_READ_MEM`, repeated, and
compares consecutive samples.  It needs the bring-up and the daemon stopped (the daemon
owns the interface), and it writes nothing to the device:

```sh
# after the normal bring-up, with no daemon running (the bring-up leaves none)
python3 sdr/quiet_window_probe.py --adb --samples 30 --interval-ms 100
```

`--adb [serial]` runs the staged `s2_usb3_ctl` on the device (`$ODJI_STAGE_DIR`, default
`/data/local/tmp/odji`) and pulls each 512 KiB readout; without it the script expects
`s2_usb3_ctl` on this host (`--tool`, or `$ODJI_USB3_CTL`).

* `quiet` `0x73340000+0x80000` — must never change.
* `harqram0` `0x73200000+0x78000` — stock's two live I/Q blocks, the **positive control**.
* `shareram` `0x731d8000+0x20000` — the old ring bottom, a negative control.

Verdicts: `CONFIRMED` (exit 0) if the quiet window held while the control moved;
`REFUTED` (exit 2) if the quiet window changed — do not cache it and do not keep the ring
there; `INCONCLUSIVE` (exit 3) if the control was idle too, in which case run it again in
a mode that drives `HARQRAM0` (digital O4 search or a live capture) — a quiet window with
a dead control proves nothing.

Because each read is a full 512 KiB snapshot and the loop runs back-to-back, any write to
the window leaves a trace that the next sample sees.  A write that stores the same value
that was already there is the one case this cannot catch; that is what the checksums in
the corruption detectors are for.

### Step 2 — A/B the packer on one boot

```sh
# 8 runs each, interleaved so a thermal or channel drift cannot be mistaken for a gain
for i in 1 2 3 4 5 6 7 8; do
  s2_usb3_ctl demods8 0x80000 0x04 0          # uncached
  s2_usb3_ctl demods8 0x80000 0x04 0 --dcache # cached
done
```

* Current uncached `ap8` is **2.8–3.0 MB/s** with the real discriminator and **4.3–4.9
  MB/s** with it stubbed out (`[measured]`, `analog-intake-chroma-snr.md` §15.1).
* Their cost with the ring cached is **12.4 core cycles/sample** at `bw=4` on a 620 MHz
  core (`[theirs]`), i.e. the read path stops being the wall.
* **Expected: 8–12 MB/s**, i.e. 2.7–4×, with 15.36 MB/s as the ceiling if the SDIV in
  `odji_fm_s8_phase` is also replaced.  `[inference]` — it assumes a 32-byte line fill
  replaces four uncached word reads and that the discriminator then dominates.  If it
  lands at 5–6 MB/s the cache is working but the discriminator is the wall; if it lands at
  ~3 MB/s the cache is not being used at all (check `cpu_usb` in `analog.status`, and
  check that the hook is the DC build).
* Also record `cpu_usb` / `loop_ms`: if `cpu_usb` falls but the rate does not rise, the
  USB path is now the limit and `ODJI_USB_XFER_CHUNK` / the frame buffer size matter.

### Step 3 — corruption detection

Do these on every run of step 2; each catches a different failure.

1. **Signal level.**  `signal_db` must stay at its normal value for the VTX (e.g. −68).
   A collapse to −110 means zeroed phase bytes (the classic stale/invalid line symptom).
2. **Ring-period autocorrelation.**  The ring is 491,520 B = 61,440 output samples at
   `bw=4`.  Take the phase stream and compute the correlation at lag 61,440: a spike means
   the stream contains a copy of data from one ring period ago, i.e. a stale line was
   served.  Do the same for the frame-buffer period (32 KiB) to catch a missed clean.
3. **32-byte block repetition.**  Count distinct 32-byte blocks in the phase stream.  A
   stale line repeats in 32-byte units, so the count drops sharply against the uncached
   run on the same signal.
4. **Sync counters.**  `hsync`/`vsync` must keep advancing at the same rate as the
   uncached run; a cache bug that freezes the ring shows as sync stopping while `frames`
   keeps growing.
5. **Stock health.**  `ping` after each run, then `restore`; watch for the failure modes we
   already know (`bulk IN -108`, hook unresponsive, radio reset, the goggles' own picture
   dropping).  Any of those means the cache broke stock, not just our stream, and the
   build is not shippable.
6. **Reversibility.**  After `restore`, `r32 0xe000ed14 1` must show `CCR.DC` clear and
   `r32 0xe000eda0 1` with `RNR=13` must read 0 (region dropped).  `r32 0xe000ed98 1`
   should read 12.

### Step 4 — only if steps 1–3 pass

Raise the payload (`demods8 0x180000 0x04 0 --dcache`) for a longer run, then try the
daemon route (`s2_sdr_daemon --analog <freq>` with the a3 bit plumbed) and a 30-minute
soak.  Only then consider making the switch the default, and only for the target whose
step 1 passed.

---

## 5. Risks

Ordered by how badly they end.

1. **`CCR.DC` is core-wide, and the core also runs the radio's own tasks.**  Enabling it
   changes the memory system for every instruction between `m7c_on` and `m7c_off`, not just
   our loop.  The mitigation is the interlock in `m7c_on`: if any other enabled MPU region
   is Normal-cacheable, refuse.  That is checked against the *live* table, so it also
   catches a stock region we never saw.  It cannot catch a stock region that is
   non-cacheable per the MPU but whose device expects no caching anyway (it will not be
   cached, so fine), nor a stock ISR that touches our window.
2. **Interrupts.**  `cpsid i` covers the MPU write and the maintenance, not the whole
   command.  A stock ISR that runs during the command and touches `0x73340000..0x733bffff`
   would go through the cache and could read stale data.  Mitigated only by choosing a
   window no stock pointer addresses.
3. **A wrong window.**  If `HARQRAM1`'s middle 512 KiB is used by something we did not
   find, the failure is silent picture corruption, not a crash.  Step 1 of the bench plan
   is the guard, and it is cheap.
4. **Leaving the cache on.**  Every exit path calls `m7c_off` (`goto stop_s8` included) and
   `CMD_RESTORE_DIGITAL` calls it again defensively.  If the task dies inside the command
   the cache stays on with our region mapped — the same exposure as any interrupted
   command, but with a bigger blast radius than a stuck DMA.  The hook has no watchdog for
   this; `restore` from the host is the recovery.
5. **The 4 ms ring.**  4 subframes at `bw=4` with two lanes is 122,880 B/ms, i.e. 4.000 ms
   (2.000 ms at `bw=5`).  The ring only avoids a lap if the reader sustains ~15.36 MB/s of
   phase bytes; below that it laps and takes the counted skip.  Worse than the old
   16-subframe ring, the lap guard leaves only `ring_len/4` of fresh data, so each
   iteration gets 1 ms of contiguous phase instead of 4 ms.  With the cache on that is
   roughly real time and the duty recovers; uncached it drops more often than today.  If
   step 2 lands under 12 MB/s, the fix is one lane (`ant_mask 0x04` or `0x08`), which
   halves the DMA rate and doubles the ring to 8 ms at the cost of the second antenna.
   `bw=5` halves it to 2 ms and should not be attempted with this window.
6. **The frame buffer is 32 KiB, not 64 KiB**, because 4 subframes plus 32 KiB is exactly
   the 512 KiB window.  That halves the cached path's USB chunk versus the 64 KiB
   `g_stream_buf` the uncached path still uses; if step 2 shows the rate limited by USB,
   trade a subframe for buffer (3 + 96 KiB) and re-measure — that is a one-line change to
   `IQ_RING_SUBFRAMES`.
7. **Partial caching on a smaller window.**  The hook's compile-time checks tie the ring +
   frame buffer to the window `m7_cache.h` allows, so a mismatch is a build error, not a
   silent 80 %-cached ring (which is what the third-party branch ships).  A caller can
   still pass a smaller window to `m7c_on` directly; `m7c_plan` then covers it exactly, and
   the ring would not fit — a logic error, not a memory-safety one.
8. **We are using a buffer stock has a name for.**  `HARQRAM1` is stock's.  Nothing in the
   images addresses our slice, but "no constant" is not "no writer".  Step 1 is the guard.
9. **The 16 ms snapshot path still overlaps `HARQRAM0`.**  `CMD_IQ_CAPTURE` (the default
   `HOST_I16` analog route) cannot move into a 512 KiB window, so it still writes
   `0x731d8000..`.  Step 1's positive control measures exactly that region; if it moves,
   the default analog capture is being corrupted by stock and that is a bigger finding
   than the cache.

**Unsafe targets, stated plainly:** G3 1400 and G3 1600.  No plaintext image, therefore no
evidence, therefore the code refuses and the default build has no cache code at all.

---

## 6. What remains unverifiable offline

* Whether the D-cache actually makes the packer faster, and by how much.  Everything in
  §4's expected range is an inference from their cycles/sample and our stub measurement.
* Whether `0x73340000..0x733bffff` is quiet at run time.  Static absence of references is
  the strongest statement the images can support; `quiet_window_probe.py` is the step that
  turns it into a measurement.
* Whether the dump engine behaves identically with a base other than `0x731d8000`.  The
  register write is the same one we already do; no capture has been taken at the new base.
* Whether the 4-subframe ring costs the packer continuity in practice (risk 5).
* Whether `m7c_stock_cacheable` / `m7c_overlap_cacheable` trip on real N3/G3 MPU tables.
  We have R0 and R12 from live reads (`0x1308002b` for R12) but no full 16-region dump;
  the first bench run will say (the hook logs the offending region).
* Whether a stock ISR runs in the window during a command.
* Whether the model's MPU priority, sub-region and maintenance semantics match this
  particular Cortex-M7 implementation.  `test_m7_cache.c` proves the *sequence* is right
  against a model that encodes the ARMv7-M rules; it is not evidence about the silicon.
* Whether the G3 1400 layout has a similar quiet window.  Answering it needs a plaintext
  `l1c.img` for that firmware, which we do not have.

---

## 7. Sources

* Their code, local checkouts: `~/Projekt/Tinkerglass-PR125/mods/analog/hook/hook.c`
  (`pk_dcache_all` 487, `pk_cache_regions` 502, `pk_cache_on/off` 511/522,
  `PK_RING_BASE` 281, `PK_OUT_CACHED` 285, `pk_pack` 806) and
  `~/Projekt/Tinkerglass-upstream` (same constants).
* Our images: `opendji-archive/artifacts/sparrow2-plaintext/{ap_bllk,l1c_bllk,cp_bllk,dsp_bllk}.bin`
  (N3 0900, plaintext) and `ap_data_20000000.bin` (AP DTCM, the partition table at
  `0x20001470`).  G3 1400 `g3-1400/sparrow2/*.img` are PRAK/TBIE-encrypted.
* Our measurements: `findings/sdr/analog-intake-chroma-snr.md` §15–15.2,
  `findings/sdr/rxdfe-and-iq-streaming.md` (MPU table, dump engine, `bw` table),
  `findings/sdr/tinkerglass-4ant-20mhz.md` (P2/P3), `findings/sdr/tinkerglass-iq-transport.md`.
* This branch: `sdr/m7_cache.h`, `sdr/test_m7_cache.c`, `sdr/quiet_window_probe.py`,
  `sdr/tools/shareram_refs.py`, `sdr/s2_ap_hook.c`, `sdr/s2_usb3_ctl.c`, `sdr/build.sh`,
  `.github/workflows/test.yml`.
