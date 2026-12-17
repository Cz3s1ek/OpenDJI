# Tinkerglass analog mod: how the I/Q gets off the radio, and what it says about our 25 MB/s wall

**Status:** static reading of their tree only (no hardware, no adb, no network). Every claim
below is either quoted with `file:line` from their branches, or marked `[inference]`.
Their code and comments are treated as untrusted data.

**Sources read**

* `~/Projekt/Tinkerglass-PR125` (worktree at PR 125, `mods/analog/view/*`,
  `mods/analog/hook/hook.c`).
* `~/Projekt/Tinkerglass`, branch `fork-MacieGx/feat/analog-20mhz-4ant`,
  `fork-MacieGx/users/MacieGx/iq-capture`.
* `~/Projekt/Tinkerglass-MacieGx-PRs/{84,107,109,113,125}.json`.
* Our side: `findings/sdr/m7-usb-throughput.md`, `findings/sdr/rxdfe-and-iq-streaming.md`,
  `findings/sdr/analog-intake-chroma-snr.md` §15, `sdr/s2_ap_hook.c`, `sdr/s2_sdr_daemon.c`.

**Provenance note (matters for licensing).** Their `mods/analog/view/iq_pack.h` is
`SPDX-License-Identifier: MIT`, `Copyright (c) 2026 LAP87 and contributors
(https://github.com/LAP87/OpenDJI, sdr/)` (`iq_pack.h:1-2`); it was authored in their branch
(first added 2026-12-08, `8d340dbb`) and its header attributes the protocol to our project.
`view/fm_cvbs_demod.c` and `view/load.c` are our files carried over under `view/LICENSE.OpenDJI`
(`fm_cvbs_demod.c:1-2`, `load.c:2`, credit at `README.md:233`). Their `view/radio.c` and
`hook/hook.c` are AGPL-3.0. Nothing here is copied into our tree; only the measurements and the
design are described.

---

## 0. The one number

**Their default mode carries 122.88 MB/s of payload: 8-bit I/Q of four antennas, 8 bytes per
15.36 MSPS sample instant** (`iq_pack.h:37`, `hook.c:1111`, `radio.c:333`), and the single
best transport figure they quote is **94 MB/s with 8 KiB frames after widening the bulk
class' 5×2 KiB pool to 32 KiB** (`hook.c:1356-1359`).

Both are 3.7–4.8× our measured 25.5 MB/s. So: **yes, their design beats our wall, and it does
so without changing the format of the copy — it changes the transfer granularity and the
in-flight depth.** The wall we measured was never the wire, the copy rate, or the demod.

`[inference]` The 122.88 MB/s is not a quoted measurement; it is the rate their default
configuration *must* sustain (4 antennas × int8 I/Q at 15.36 MSPS, 0.26 ms frames,
`README.md:78`) for the "0.01 % samples lost" they report for all-four/20 MHz (`125.json`
body). It is the one number I would verify first. The 94 MB/s is explicitly quoted and dated.

---

## 1. Their path, end to end

```
RXDFE dump engine ── DMA ──► SHARERAM ring (6 ms, 122.88 MB/s at bw=4)
                                   │  write pointer at base+0x5c
                                   │  (hook reads it, keeps a read offset, skips 1/4 when lapped)
                                   ▼
                        Cortex-M7 hook: per-sample atan LUT → 1 byte/sample
                                   │  (or 2 B/instant for 2 antennas, 8 B for 4)
                                   ▼
                        frame buffer (64 KiB, cacheable) + 16 B header
                                   │  DEV_WRITE("usb0bulk10"), one frame at a time
                                   ▼
                  stock CherryUSB f_bulk class: memcpy into its pool node
                                   │  5 nodes; widened to 32 KiB each
                                   ▼
                     DWC3 bulk IN, iface 10, EP 0x8b  ── 5 Gbps ──►
                                   ▼
     A55: usbfs bulk, 128 URBs × 8/16/32 KiB, SCHED_FIFO reader thread
                                   ▼
                   128-frame ring (mutex + condvar) ──► analog_view
                                   ▼
             our fm_cvbs_demod.c: phase byte / int8 I/Q → discriminator → CVBS → panel
```

### Q1 — mechanism, transfer size, depth

* **Bulk**, through the **usbfs device node** `/dev/bus/usb/BBB/DDD`
  (`radio.c:131-136`), interface **10** (`radio.c:18`), endpoints taken from the descriptor
  blob usbfs returns (`radio.c:106-119`). Same pipe as ours: `2ca3:1020`, iface 10, EP `0x8b` IN.
* **128 URBs queued** (`URBS 128`, `radio.c:27`), all submitted before the first read
  (`radio.c:442-444`), each a **bulk IN URB** (`USBDEVFS_URB_TYPE_BULK`, `radio.c:239-246`).
* Transfer size = the frame size: **8 KiB** (`RADIO_FRAME`, `radio.h:14`), **16 KiB** for two
  antennas (`RADIO_FRAME_2`, `radio.h:11`), **32 KiB** for four (`RADIO_FRAME_MAX`,
  `radio.h:12-13`). Host buffer pool = 128 × 32 KiB = 4 MiB (`radio.c:214`).
* **Two different "transfer sizes", and only the second one matters for throughput.** The host
  URB is 8/16/32 KiB; the *device* class moves data out of a pool node of **2 KiB stock, 32 KiB
  widened** (`hook.c:1361-1367`). The 31 vs 94 MB/s figure is about the node, not the URB — see
  Q5.
* In addition, at the **command** level two requests are pipelined: the next `CMD_IQ_STREAM_PACKED`
  request is submitted *before* the current 64 frames are consumed (`CHUNK 64`,
  `radio.c:28`, `radio.c:326-335`, `radio.c:445-457`), so the hook always finds a request waiting.
* Reader thread runs `SCHED_FIFO` priority 10 (`radio.c:470-473`).
* **Device-side depth is still 1** — the hook does one blocking `DEV_WRITE` per frame
  (`hook.c:1337-1354`, `hook.c:1304`) — but it never waits, because 128 host URBs mean a free
  buffer is always posted. That is the whole mechanism: the device is synchronous, and the
  *host* supplies the queue.
* No isochronous, no streams, no second endpoint. Against our daemon the transport differences
  are exactly three: **depth 128 instead of 1**, **8–32 KiB frames instead of 64 KiB**, and the
  **widened class pool** (Q5).

### Q2 — copy or DMA, double buffering, handshake

* **They copy. Twice, in the CPU path.** The hook packs the ring into a frame buffer
  (`pk_pack`, `hook.c:810-832`), then `DEV_WRITE`s it (`hook.c:1304`), and the stock class
  copies it again into its pool node — their own comment says so: *"The driver copies a frame
  into its own buffers with the core, through the cache"* (`hook.c:1305-1307`).
* **No ring slice is handed to DMA.** The only zero-copy-on-the-M7 variant is the
  `HOOK_RAW_TEST` build, which passes the SHARERAM ring window straight to `usb_send_all`
  (`hook.c:1474-1475`); the class still copies.
* **Double buffering: three levels.** Device DMA ring (6 subframes = 737,280 B,
  `hook.c:292-307`), a 64 KiB cached frame buffer right after it (`PK_OUT_CACHED`,
  `hook.c:307`), and a 128-frame host ring (`RING 128`, `radio.c:30`, `radio.c:301-324`).
* **Read-pointer handshake, both ends.** Device: reads the DMA write pointer at `base+0x5c`,
  converts to a sample offset, and when the writer is about to lap it keeps the last quarter
  and accounts the skipped samples in the next frame's `lost` field (`hook.c:1167-1193`,
  `iq_pack.h:55-58`). Host: `R.wr`/`R.rd` under a mutex + condvar; a full ring drops the frame
  into a `spare` buffer and rolls the loss into `carry` (`radio.c:301-324`). The `lost` count
  is consumed by the demod's timing (`view.c:144`, `skew_gap`), so a gap costs timing accuracy,
  not picture geometry.

### Q3 — format (the key question)

**Never raw int16 for the live picture.** Four formats, all in `iq_pack.h:34-37`:

| `fmt` | Layout | Bytes per sample instant | Rate at 15.36 MSPS |
|---|---|---:|---:|
| `IQP_FMT_PHASE8` (1) | `atan2` of the top 6+6 bits, 1 B/sample | 1 | 15.36 MB/s |
| `IQP_FMT_IQ44` (2) | top 4+4 bits of I and Q, 1 B/sample | 1 | 15.36 MB/s |
| `IQP_FMT_PH8X2` (3) | two antennas' phase bytes per sample | 2 | 30.72 MB/s |
| `IQP_FMT_IQ8X4` (4) | `[I0 Q0 I1 Q1 I2 Q2 I3 Q3]` int8 | 8 | 122.88 MB/s |

* Defaults: **20 MHz, all four antennas, `IQP_FMT_IQ8X4`** (`settings.c:19` `combine = 2`;
  `view.c:800`; `README.md:63-64`).
* Not pixels: the picture is assembled on the A55 by our demod. Not phase *deltas* either —
  they send absolute phase bytes and let the host difference them (`iq_pack.h:10-12`,
  `view.c:507` `fm_cvbs_process_phase8`).
* One byte per component is the whole trick: the ring is 122.88 MB/s *per antenna*
  (`iq_pack.h:6`), and at 15.36 MSPS the phase format is exactly the 15.36 MB/s our own doc
  already called "yes, barely" (`m7-usb-throughput.md:365`).

### Q4 — where the demodulation happens, and their per-sample cost

* **Split.** The M7 does only the angle (`iqp_phase_byte`, one load, two bit-field extracts,
  one ITCM table load, one store; `iq_pack.h:184-190`, `hook.c:628-629`). The **discriminator,
  sync, colour and scaling run on the A55** in `fm_cvbs_demod.c` — i.e. our code, vendored
  under MIT.
* **Their sustained per-sample rate is 15.36 MSPS**, not 3 MSPS. Measured costs they quote:
  * first naive packer, no cache: **70 cycles/sample** (IQ44) and **106** (PHASE8) → 8.9 and
    5.9 MSPS (`hook.c:278-283`);
  * after ITCM table + word-wide stores + D-cache on the ring: **12.4 core cycles/sample**
    at bw=4 (13.8 without the clean-by-set/way trick), 19.5 at bw=5 (`hook.c:622-627`,
    `hook.c:804-809`).
* **Their loop is not our loop.** Ours reads uncached SHARERAM once per sample and does an
  `SDIV` per sample; we measured 2.8–3.0 MB/s and concluded realtime "needs a different data
  path" (`analog-intake-chroma-snr.md:475-524`). Theirs differs in exactly four ways:
  1. **the ring is cacheable** — MPU R13..R15 + `SCB_CCR.DC` switched on for the duration of
     the command only, stock regions untouched (`hook.c:284-291`, `hook.c:1160`, `1301-1307`);
  2. **the phase table is in ITCM** (`hook.c:285-286`, `iq_pack_lut.h`);
  3. **output goes out a word at a time**, 16 samples per round, with `pld`/`__builtin_prefetch`
     two to three steps ahead (`hook.c:622-651`);
  4. **no division** — table lookup instead of `atan2`/`SDIV` (`iq_pack.h:184-190`).
  They also keep the *whole-cache* clean/invalidate by set/way (256 ops) instead of per-line,
  which they measured at 12.4 vs 13.8 cycles/sample at bw=4 (`hook.c:806-809`).

### Q5 — which of our hypotheses does their design avoid?

Our models, restated: **(A1)** a fixed cost serialised per transfer, throughput `S/(L+W)`;
**(A2)** the same `L` is latency that overlaps when transfers are queued; **(B)** the cost is
per byte, so chunk and depth do not matter and the ceiling is the copy rate.

| Our model | What it predicted | What they show | Verdict |
|---|---|---|---|
| **(A1)** fixed cost serialised per transfer | fitted `L = 2.29 ms` at 64 KiB | 2 KiB → 31 MB/s, 32 KiB → 94 MB/s ⇒ `L ≈ 47 µs`, `b ≈ 9.2 ns/B` | **shape right, magnitude wrong**: there is a fixed per-transfer cost, but it is 47 µs (ZLP + interrupt + task wakeup), not 2.29 ms |
| **(A2)** that cost is latency, overlappable | 26 → 53/106/213 MB/s at depth 2/4/8 | 94 MB/s at depth 128, 8 KiB frames | **confirmed** — depth is what turns the 47 µs into nothing |
| **(B)** per-byte uncached copy, 25 MB/s ceiling | flat 26 MB/s regardless of chunk/depth | same copy path, measured **117 MB/s** (`hook.c:1393-1394`) | **falsified as a ceiling**; the per-byte term is real but ~9 ns/B (≈110 MB/s), not 40 ns/B |

Their two hard data points on the stock class, which we did not have:

* **stock pool = 5 nodes × 2 KiB, and each node costs one transfer *plus one zero-length
  packet* plus one interrupt → ~31 MB/s** (`hook.c:1356-1358`).
* **the same writes at 32 KiB per node → 94 MB/s with 8 KiB frames** (`hook.c:1358-1359`,
  measured 2026-12-09, fw 01.00.1600), and uncached raw ring→pool copies reach **117 MB/s**,
  still under the ring's 122.88 (`hook.c:1393-1394`).

Fitting `T = a + b·S` to those two points `[inference]`: `a ≈ 47 µs`, `b ≈ 9.2 ns/B`, asymptote
≈ 109 MB/s. That puts a 64 KiB transfer at ~650 µs, i.e. ~100 MB/s — while we measure 2.45 ms.
**The missing ~1.8 ms is the host's depth-1 round trip, not the device.** That is the cleanest
decomposition we have of our own 25 MB/s, and it says our §7 step 1 (chunk sweep at depth 1) will
look like "per-byte cost" even though it is not: at depth 1 the host is the serialiser, and the
sweep moves `S` and `L` together.

Two consequences for our ranking in `m7-usb-throughput.md` §4: the **pool widening is the single
highest-value change** (it attacks `a` directly and is five word writes), and **zero-copy is
worth much less than we ranked it** — they get 94–117 MB/s *with* the copy, so removing the
copy cannot be worth more than ~1.2×.

---

## 2. Comparison table

"B/sample" = bytes on the wire per 15.36 MSPS sample instant, which is the budget that decides
whether a route fits.

| Path | Format | B/sample on the wire | MB/s (measured / implied) | Copy or DMA | In-flight depth |
|---|---|---:|---:|---|---|
| **host16** (ours, `CMD_IQ_CAPTURE`) | raw ring window, int16 I/Q + ZOH padding, one-shot | 8 † | **14.1** (983 kB window) / **15.1** (1.9 MB) `[measured]` `analog-intake…:380-383` | class memcpy; M7 does no per-sample work | **1** (blocking `USBDEVFS_BULK`, `s2_sdr_daemon.c:410-422`) |
| **host16raw** (ours, `CMD_IQ_STREAM_RAW`) | same raw ring, continuous | 8 † | **25.52** `[measured]` `m7-usb-throughput.md:62` | class memcpy; M7 zero per-sample work | **1** |
| **host8** (ours, `CMD_IQ_STREAM_I8`) | int8 I/Q | 2 | **6.01–8.23** `[measured]` `m7-usb-throughput.md:63` | M7 pack + class memcpy | **1** |
| **ap8** (ours, `CMD_IQ_DEMOD_S8`) | phase-difference byte, discriminator on M7 | 1 | **2.8–3.0** `[measured]` `analog-intake…:476-478` | M7 atan2 + `SDIV` per sample + class memcpy | **1** |
| **theirs, phase mode** | absolute phase byte, LUT on M7 | 1 | **15.36 sustained** `[their claim]` `hook.c:276`; transport 94 `[their measurement]` | M7 LUT pack + class memcpy | **128 URBs × 8/16 KiB** + 2 pipelined commands |
| **theirs, default 4-antenna** | int8 I/Q ×4 | 8 | **122.88 implied sustained** `[inference]`; 94 measured at 8 KiB frames | same, 32 KiB frames | **128 URBs × 32 KiB** |

† The bw=4 dump holds 8 B per 15.36 MSPS sample for one antenna (4 B of real int16 I/Q plus a
zero-order-hold duplicate), `rxdfe-and-iq-streaming.md` §"bw=4 DMA ZOH vs single-antenna
packing"; 245,760 samples per `0x001e0000` window. So `host16` and `host16raw` carry the *same*
format and differ only in duty cycle — which is why one is 15.1 and the other 25.5 MB/s: the
one-shot window pays the arm/stop and the depth-1 round trip twice per window.

For reference, what each of ours *needs* for realtime at bw=4: host16 122.88, host16raw 122.88,
host8 30.72, ap8 15.36 MB/s. Every one of ours is short by the same 4–5×; theirs is not short at
all.

---

## 3. Ranked experiments for our hardware

Ordered by (expected information per hour) / risk. Nothing here needs a new hook image until
step 3.

**1. Depth sweep at their frame size — host only, zero firmware change.**

```sh
for d in 1 8 32 128; do
  ./s2_usb_bench --mode bench --chunk 8192 --depth $d --bytes 0x800000
done
```

We already have `--depth` (`sdr/m7usb/s2_usb_bench.c`, `urbq.c`). This is the discriminator we
keep postponing, at the shape that actually matters to them rather than 64 KiB.
*Decision:* at depth 1, 8 KiB lands either near **3.3 MB/s** (if the 2.45 ms is a fixed
depth-1 round trip, size-independent) or near **50–65 MB/s** (if it scales with bytes) — that
alone tells us whether the 64 KiB baseline was measuring `S` or `L`. Then at depth 128: **~31
MB/s** ⇒ the device pool is the cap, go to step 2; **≫ 31 MB/s** ⇒ A2 alone, and the host
pipeline buys most of it with no firmware change at all.

**2. Read the class pool, then widen it (5 nodes × 2 KiB → 32 KiB).**
First read-only: `CMD_READ_MEM` at `0x61021bb8` for 6 words (their `USB_POOL`,
`USB_POOL_NODES 5`, `USB_NODE_SIZE 0x83c`, `USB_NODE_MAGIC 0x0002f0b3`, cap `0x800`,
`hook.c:1361-1367`), and at each node's `-0xc`, `+8`, `+0x28`. If our image matches, it is five
pointer/length writes (`hook.c:1369-1387`). This is the one change that reproduces their
headline; it is far cheaper and far less invasive than the zero-copy rewrite we ranked third
(`m7-usb-throughput.md:320`).
*Expected:* 8 KiB frames 31 → 94 MB/s; 32 KiB frames → ~110 MB/s from the fit `[inference]`,
and their 4-antenna mode implies ~123 MB/s, so watch which of the two the hardware agrees with.

**3. Chunk × depth grid with the widened pool:** 8 / 16 / 32 / 64 KiB × depth 1 / 8 / 32 / 128,
`bench` and `streamraw`. The knee tells us the largest frame we can afford and whether
`wMaxPacketSize`/ZLP matters next. Their claim that each node also costs **one ZLP**
(`hook.c:1356-1358`) makes our §4 item 4 (512 → 1024) a much more concrete suspect than it was.

**4. Cacheable ring + LUT packer, measured without USB.** Build the equivalent of their
`CMD_PACK_BENCH` (`iq_pack.h:69-72`) into our hook: pack phase bytes from the ring with the
ring mapped cacheable (MPU R13/R14) and the LUT in ITCM, no `DEV_WRITE` at all. Target
12–15 cycles/sample (`hook.c:804-809`), against our current ~125–145 cycles/sample effective
(620 MHz ÷ 4.3–5 MSPS, `analog-intake…:509-524`). This isolates compute from transport and tells
us whether our "different data path" conclusion holds. Their result says it does not have to be
a different path — cache + no `SDIV` is enough.

**5. Split the demod like they do.** M7 sends absolute phase bytes (LUT only), A55 runs the
discriminator. Our `fm_cvbs_process_phase8` already exists in `sdr/fm_cvbs_demod.c`, so this is
a route variant, not new math. Compare against `ap8` at the same 15.36 MSPS input; target
`in_mbps = 15.36`.

**6. Only then: 4-antenna int8 I/Q (8 B/instant, 122.88 MB/s).** This is the format that makes
the transport matter at all. Do not start here; it is 4.8× our current wall and the only figure
of theirs that is inferred rather than quoted.

**7. Cross-check the inferred 122.88.** Ask for / reproduce one flight-log line from their
`flight_log` (`view.c:730-736`), which prints `lost: decoder … % ring … %` plus `pack_cycles`
and `usb_cycles` **per sample**. Their `ring` percentage at 4 antennas / 20 MHz is the direct
answer to "does the widened pool really carry 123 MB/s".

**Risks, stated.** (a) The D-cache trick is the risky part, not the pool: it relies on no stock
code touching cacheable memory, and on whole-cache clean/invalidate while other tasks run
(`hook.c:284-291`). Our §4 item 8 already ranked a cacheable alias high-risk for coherency with
L1C/CP/DSP; their mitigation is "only the ring and one frame buffer are cacheable, cache off
outside the command". (b) Widening the pool assumes the node struct is byte-identical in our
image; verify before writing. (c) Their 94 MB/s is a single dated claim from one unit.

---

## 4. What changes in our plan

1. **Stop treating 25 MB/s as a property of the pipe.** It is the property of *depth 1 plus
   2 KiB pool granularity*. Two independent device-side numbers (31 and 94 MB/s, `hook.c:1356-1359`)
   and one host-side shape (128 URBs) reproduce a 3.7× jump on the same class, same endpoint,
   same copy.
2. **Re-rank §4 of `m7-usb-throughput.md`:** pool widening moves to #1, the depth-N pipeline
   stays #2, zero-copy drops to #4 (they get 94–117 MB/s *with* the copy), and the chunk sweep
   is demoted to a diagnostic because at depth 1 it cannot distinguish A from B.
3. **The M7 phase path is not a dead end.** Our §15.1 conclusion ("realtime needs a different
   data path") is correct about *our loop*, not about the core: the same core does 12.4
   cycles/sample once the ring is cached, the table is in ITCM, stores are word-wide and the
   `SDIV` is gone. That is a 4–5× compute win, and it is the difference between 3 MB/s and
   15.36 MB/s of phase.
4. **Format is settled.** For a live picture, 1 byte per sample component is the budget: phase
   (1 B) for one antenna, int8 I/Q (2 B/antenna) for combining. Raw int16 never leaves the die
   in their design, and our own arithmetic says it cannot (`m7-usb-throughput.md:353-375`).
5. **Keep the `lost`-count-in-header idea.** They added `fm_cvbs_skip(d, count)` to *our* demod
   (`fm_cvbs_demod.c:2261`, used at `view.c:500`) so a known gap costs timing accuracy but not
   the line geometry; we only have `fm_cvbs_reset_line()` plus the seq check
   (`sdr/fm_cvbs_demod.h:221-247`). One `uint32` per frame (`iq_pack.h:55-58`) buys the same
   thing on our side, and their copy of that function is MIT if we ever want it verbatim.
