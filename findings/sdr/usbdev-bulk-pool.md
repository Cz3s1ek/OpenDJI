# Where the device-side USB cap is: the bulk class moves one 2 KiB element per DMA

## External G3 throughput measurements

The [9 December 2026 G3 report](https://github.com/raven-analog/raven/blob/e411663bcc9d41129eede4f6e5df1ef04aa383ee/docs/USB-TX-POOL.md) covers build 38460.
The table gives bulk throughput for a 128 MiB transfer. The report also
records matching checksums on a separate memory read across all sizes.

| Device TX buffer | Throughput (MB/s) |
|---|---:|
| 2 KiB (stock) | 28.4–30.1 |
| 8 KiB | 73.4–74.6 |
| 16 KiB | 97.3–97.9 |
| 32 KiB | 114.5–117.9 |

A separate 30-second FM_S8 run without a transmitter delivered 2.43 MS/s
at 2 KiB and 14.04 MS/s at 32 KiB. Resyncs fell from 29 to zero, while
the reported skipped fraction remained 8.2% at 32 KiB. Zero USB resyncs
can therefore coexist with missing samples upstream. These figures do
not establish continuous video, N3 throughput or a decoder frame rate.

## OpenDJI baseline

**Status:** static reading of the stock AP image + host-side build/tests. **No
hardware run yet.** Every throughput number is tagged `[measured]` (with the
document it came from), `[their measurement]`, or `[estimate]` (with its basis).
The addresses are from the *live* firmware, not a look-alike build.

**Scope:** the AP side of the `usb0bulk10` bulk-IN pipe (`2ca3:1020`, iface 10,
EP `0x8b`) — i.e. what `DEV_WRITE()` in `sdr/s2_ap_hook.c` does inside the stock
CherryUSB `f_bulk` class. Host depth is already solved (PR #49/#50): depth 1 is
11 MB/s, depth 8/16/32 is ~30–32 MB/s and flat. This document answers *what that
30–32 MB/s is*, and what our code can do about it.

**Image:** `~/.opendji-safe/decrypted/V01.00.0900/ap_BLLK.bin`
(N3 `zv300`, fw `01.00.0900`, 325,436 B, md5 `7fe99d17…e03b2d`). Every address
below is a file offset == Thumb address, as with `sdr/m7usb/disasm.py`. The
older `artifacts/sparrow2-plaintext/ap_bllk.bin` (an `0800` build) has the same
code shifted by ~-0x1b8; the constants are identical.

Companions: [`urb-pool.md`](urb-pool.md) (the host pipeline and its measurement),
[`tinkerglass-iq-transport.md`](tinkerglass-iq-transport.md) (their 94 MB/s),
[`m7-usb-throughput.md`](m7-usb-throughput.md) (the earlier models).

---

## 0. TL;DR

* The stock class moves **one 2 KiB pool element per DMA transfer**. In our own
  0900 image: `usbd_bulk_init` stores `(0x800, 5)` twice at `0xa458..0xa462`, and
  `usbd_bulk_write` loops `n = min(elem->cap, remaining); memcpy; queue` at
  `0xabcc..0xac18`. A 64 KiB `DEV_WRITE` is therefore **32 submissions on one
  endpoint**, each with its own completion, ZLP and task wakeup.
* 2048 B / 32.6 MB/s = **62.8 µs per element** `[measured]`. The third-party
  `T = 47 µs + 9.2 ns/B` fit gives 65.8 µs at 2 KiB, i.e. **31.1 MB/s**
  `[their measurement]`. Our saturation and their stock-pool number are the same
  mechanism to within 5 %, independently measured on two units.
* So the cap is **(a) the CherryUSB pool element size**, not (b) our
  `DEV_WRITE` chunking (our own matrix is flat 8→64 KiB once the host keeps
  buffers posted), not (c) max packet (a 2 KiB element is 4 × 512 B packets —
  5 µs of wire time, not 63 µs), and not (d) the host handshake (depth 8→32 does
  not move the number).
* The element size is plain RAM, and all five elements are enumerable through
  `mp+0x14` (pointer array) / `mp+0x18` (count). Widening it is **two word
  writes per element**, exactly what tinkerglass does. `CMD_USB_POOL` (id 19)
  implements it behind a compile-time flag, a magic word and a shape check.
* Expected: 8 KiB element → **66.9 MB/s**, 16 KiB → **82.9 MB/s**, 32 KiB →
  **94.0 MB/s** `[estimate]`, from the same fit. The first two fit in our 256 KiB
  hook `.bss`; the third does not (5 × 32 KiB = 160 KiB on top of ~100 KiB).

---

## 1. The mechanism, with addresses

### 1.1 The pool is five 0x800 elements, twice

`usbd_bulk_init` (`0xa3cc`) allocates the 0xbc-byte class and stores the two
directions' `(size, count)` pairs:

```
0xa41a  movs r0, #0xbc          ; class instance
0xa454  movs r1, #5             ; count
0xa458  mov.w r0, #0x800        ; element payload
0xa45e  strd r0, r1, [r4, #8]   ; cfg0 = 0x800 / 5
0xa462  strd r0, r1, [r4, #0x10]; cfg1 = 0x800 / 5
```

`usbd_bulk_start` (`0xa924`) turns each pair into a pool: `class+0xb4` from
cfg0 and `class+0xb0` from cfg1 (`0xa950..0xa9ae`, via `0x152dc` / `0x151d8`).
The write path (device→host, §1.2) uses `class+0xb4`, so **cfg0 is the
device→host pair**; cfg1 is the host→device pair.

An element is one `malloc(size + 0x3c)` (`element_create`, `0x27bc6`), and the
0x3c-byte header holds the DMA fields:

```
0x27bcc  adds r0, #0x3c         ; 0x83c-byte node
0x27bd8  str  r0, [r4, #8]      ; elem+0x00 = node+0x3c   (buf)
0x27be2  strd r0, r6, [r4,#0xc] ; elem+0x08 = size (cap), elem+0x0c = 0 (actual)
```

`0x83c = 0x3c + 0x800` is exactly the `USB_NODE_SIZE` the third-party stack
reports for the stock pool. Five of them are allocated by `0x27cc0`, which also
keeps the pointer array that makes the widen trivial:

```
0x27ce4  str r0, [r5, #0x14]    ; mp+0x14 = element pointer array
0x27cea  str r6, [r5, #0x18]    ; mp+0x18 = count
```

where `mp = pool + 4` and `pool = *(uint32_t *)(class + 0xb4)`.

### 1.2 The write loop is per element

`usbd_bulk_write` (`0xab80`) — the function our `DEV_WRITE()` lands in — walks
the caller's buffer one element at a time:

```
0xabbc  ldr.w r0, [sl, #0xb4]   ; write pool (device->host)
0xabc2  adds r0, r0, #4         ; mp
0xabc4  bl  0x27c82             ; element = mailbox take(mp), blocking 10 ms
0xabcc  ldr  r0, [r4, #8]       ; cap
0xabd0  cmp  r0, r6             ; remaining
0xabd4  mov  r6, r0             ; n = min(cap, remaining)
0xabd6  ldr  r0, [r4]           ; buf
0xabdc  bl  0x1570              ; memcpy(elem->buf, src, n)
0xabe0  str  r6, [r4, #0xc]     ; actual = n
0xabe4  ldr.w r0, [r8, #0x50]   ; ep = class+0x98  (EP 0x8b IN)
0xabec  bl  0x15380             ; usb_ep_queue(ep, elem)
0xac16  add  r5, r6             ; src += n
0xac18  cmp  r5, r7 ; blo 0xabb4; loop
```

There is no batching anywhere: one element is one `usb_ep_queue`, so one TRB,
one completion interrupt, one (short-packet) ZLP because 2048 is a multiple of
the 512-byte max packet, and one task wakeup to refill it.

The read direction has the same shape (`0xa6da` with the class byte ring,
`0xaaf4` without; both draw from `class+0xb0`) and is why a *command* read
returns at most one element, too.

### 1.3 The arithmetic

```
2048 B / 32.6 MB/s (best N3 depth-32 row)   = 62.8 us per element   [measured]
T(2 KiB) = 47 us + 9.2 ns/B * 2048          = 65.8 us -> 31.1 MB/s [their fit]
```

Our 5 % margin is the same direction as our slightly better `CMD_BENCH_TX`
number, and both are far from any per-byte-only model (which would need
~2.4 ms for 64 KiB, not 32 × 63 µs = 2.0 ms plus the 0.34 ms host gap the
earlier fit already predicted for the stock pool).

---

## 2. What is *not* the cap

| Candidate | Verdict | Evidence |
|---|---|---|
| (b) `DEV_WRITE` chunking in our hook | **excluded** | N3 depth ≥ 8: 8 KiB → 29.5, 16 KiB → 30.3, 32 KiB → 30.4, 64 KiB → 28.4 MB/s. If our 64 KiB chunk were the serialiser, the rows would differ. The class re-splits every call to 2 KiB anyway, so the chunk only decides how many `DEV_WRITE` calls wrap the same 32 elements. |
| (c) `wMaxPacketSize = 512` | **not the cap, still a defect** | 2048 B is 4 packets; at 5 Gbps that is ~5 µs of wire time against 63 µs of overhead. Raising it to 1024 would shave ~2.5 µs per element (~4 %), and would break enumeration if the SS companion descriptor disagreed. Keep it as a follow-up, not the fix. |
| (d) handshake / retry | **excluded** | Depth 8 → 16 → 32 is 29.5 → 28.8 → 32.6 MB/s, i.e. flat. The device never waits for the host once ≥ 8 URBs are posted; the 5-element pool is deeper than the host gap. `mode=async` in every row. |
| (a) pool element size/count | **the cap** | §1; 62.8 µs measured vs 65.8 µs predicted for one 2 KiB element. |

---

## 3. What the third-party stack does differently

Their hook does one blocking `DEV_WRITE` per 8 KiB frame against the same class,
with 128 host URBs posted (`tinkerglass-iq-transport.md` §Q1). The transfer
difference is therefore *not* the host depth and *not* the frame size — it is
that they widen the class pool to 32 KiB, so each `DEV_WRITE` fills **one**
element instead of four, and the per-element 47 µs is amortised 16×:

| Device element | Elements per 8 KiB write | Predicted MB/s |
|---:|---:|---:|
| 2 KiB (stock) | 4 | 31.1 |
| 8 KiB | 1 | 66.9 |
| 16 KiB | 1 (half used) | 82.9 |
| 32 KiB | 1 (quarter used) | 94.0 |

`[estimate]`, same fit. Their measured 94 MB/s at 32 KiB and 31 MB/s at 2 KiB
bracket our 30–32 MB/s exactly.

**What we adopt:** the element widening (pointer + capacity), nothing else.
We keep our own host pipeline, our own frame format and our own daemon.

---

## 4. The change (default off)

`sdr/s2_ap_hook.c` gains `CMD_USB_POOL` (id 19):

| `a0` | Action |
|---|---|
| 0 | **report** — read-only. Returns the class address, the `(size,count)` configs, the ring mask, the two pools, `mp`, the element array and all five `{elem, buf, cap}` triples. Available in *every* build; touches nothing. |
| 1 | **widen** — `a1` = element size (512-aligned, 4 KiB…`ODJI_USB_POOL_NODE`), `a2` = `0x0d1b0001`. Only in an `ODJI_USB_POOL_WIDEN=1` build. |
| 2 | **revert** — restores the saved `{buf, cap}` pairs. |

Safety properties, all of them load-bearing:

* **Compile-time off.** `ODJI_USB_POOL_WIDEN` defaults to 0. The default image
  carries only the report; the five 16 KiB buffers and the widen/revert code do
  not exist, so nothing can fire by accident.
* **Runtime off.** Even in the widen build, nothing happens at boot. The action
  needs the magic word, so a stray `w32` cannot reach it.
* **Shape check before any write.** The class is identified by *both*
  `(0x800, 5)` config words *and* a live five-element pool whose `mp` array and
  every element pointer are inside USBHEAP (`0x61000000..0x61200000`). Any
  mismatch returns status 2 and writes nothing. The container offset
  (`class = dev - delta`) is tried over `{0x1c, 0x48, 0x00, 0x2c}` and the
  report prints which one matched, so a firmware change shows up as
  `delta=0` instead of a bad poke.
* **Every pointer is range-checked before it is dereferenced**, in both the
  report and the widen. A wrong candidate fails; it cannot fault the AP.
* **Idle-only.** The widen refuses (status 8) unless all five elements are
  parked in the mailbox (`mp+0x10 == 5`). Rewriting `buf`/`cap` under an armed
  transfer would hand the completion callback a different buffer than the TRB
  already describes.
* **Idempotent and reversible.** A second widen returns 7; revert restores the
  exact saved values.
* **Revalidated before every revert.** The widen records the class, the pool,
  the `mp` array and all five element pointers; `revert` re-checks them and
  returns 9 (writing nothing) if any of them changed, dropping the record. A
  report that finds the class gone also drops it (`widened=2`). See §4.1.
* **Transparent to small callers.** The class delivers `min(request, cap)`, so
  the daemon's 2 KiB command reads are unchanged; only callers that ask for more
  (the bench, the streamer) see the larger transfers.

Build and use:

```sh
cd sdr
ODJI_USB_POOL_WIDEN=1 bash build.sh        # -> s2_ap_hook_pool.bin (+ G3 pair)
# default build stays s2_ap_hook.bin, report only

./s2_usb3_ctl pool                 # report: expect wp count=5, cap=2048
./s2_usb3_ctl pool widen 8192      # status=0, cap=8192 on all five
./s2_usb3_ctl pool widen 16384     # or the full slot (the default)
./s2_usb3_ctl pool revert          # back to 2048
```

`size` is 512-aligned and must not exceed the build's `ODJI_USB_POOL_NODE`
(16384), because the five replacement buffers are one static slot each; a
larger slot is a rebuild (`-DODJI_USB_POOL_NODE=<n>`), and 32 KiB does not fit
today (5 × 32 KiB on top of the existing ~100 KiB exceeds the 256 KiB
`HOOK_RAM`, so it also needs a linker-script change). The tool prints that
guidance on status 6 instead of silently refusing.

### 4.1 Teardown and reconnect

The element descriptors are created once, in `usbd_bulk_init`, and
`usbd_bulk_start` (`0xa924`) **reuses** an existing pool:

```
0xa95c  ldr.w r0, [r4, #0xb4]    ; pool already there?
0xa960  cbz   r0, 0xa976         ; NULL -> create
0xa962  b     0xa97c             ; else store it back unchanged
```

So a bus reset, a replug or a host re-enumeration (which re-runs the class
start on `SET_CONFIGURATION`) does **not** re-create the elements, and the
widened `buf`/`cap` survive. The only destroy sites in the whole image are the
start *error* path (`0xa9ca`, after a failed second `pool_create`) and one
unrelated class deinit at `0x286dc`/`0x286e6` that operates on pools at
`+0x14`/`+0x18`, not the bulk class' `+0xb0`/`+0xb4`. There is no bulk-class
deinit that frees the pools.

Two things follow, and the code implements both:

* **The node is what a destructor gets, not the buffer.** Pool destroy
  (`0x15344`) walks the `mp` array and calls `[elem+0x28]` with `r0 = elem-8`,
  i.e. the `malloc`'d node base. The stock `buf` is an *interior* pointer
  (`node+0x3c`), so a destructor that freed `buf` would already be wrong for
  the stock layout; it frees the node. Our `.bss` buffer is therefore never
  handed to the allocator. What a teardown *would* invalidate is our record,
  not our memory.
* **A stale record is still a use-after-free write.** If a destroy ever runs,
  `g_pool_elem[]` dangles and `pool revert` would write into freed memory. So
  `revert` revalidates class → pool → array → element[i], *and* that each
  element still points at our buffer with our cap (so a stock element that
  landed on the same address after a re-create cannot be "reverted" to a stale
  saved pointer). Any mismatch returns status 9, writes nothing, and drops the
  record (`widened=2`).
  Operationally: widen immediately before a bench and revert immediately after
  it; do not leave a unit widened across a bring-up.

---

## 5. Bench plan (one session, isolates the change)

Prerequisites as in `urb-pool.md` §4: goggles booted, `s2_ap_bringup.py` done,
**daemon stopped**, hook running, and — for the widen build — that hook image
pushed. `bench-async` streams `CMD_BENCH_TX` from a fixed region, so no DFE and
no VTX are needed.

```sh
# 0. the measurement that pins the hypothesis (works on the default image)
./s2_usb3_ctl pool
#    expect: delta=0x1c class=0x61xxxxxx cfg0=2048/5 cfg1=2048/5
#            wp count=5  elem[i] cap=2048  buf= elem[i]+0x3c
#    any other shape -> stop; the hypothesis is wrong for this image

# 1. baseline, 8 MiB, the rows we already have
./s2_usb3_ctl bench-async 0x731d8000 0x800000 8192 32     # expect ~30-32

# 2. widen and repeat the same command
./s2_usb3_ctl pool widen 16384
./s2_usb3_ctl bench-async 0x731d8000 0x800000 8192 32     # expect ~83

# 3. the chunk × depth grid, to see the new knee
for c in 8192 16384 32768 65536; do
  for d in 1 8 32; do
    ./s2_usb3_ctl bench-async 0x731d8000 0x800000 "$c" "$d"
  done
done

# 4. correctness: the async stream must still be byte-identical
./s2_usb3_ctl streamraw 0x800000 0x04 4 1 /tmp/w.bin async 8192 8
cmp /tmp/w.bin /tmp/sync.bin          # /tmp/sync.bin from before the widen

# 5. put it back
./s2_usb3_ctl pool revert
./s2_usb3_ctl bench-async 0x731d8000 0x800000 8192 32     # back to ~30
```

### 5.1 Falsification

| Observation | Reading |
|---|---|
| report shows `cap=2048`, `count=5`, `buf=elem+0x3c` | The 2 KiB-element hypothesis holds on our unit. |
| report shows `delta=0` or a different shape | The class layout differs from `0900`; do **not** widen. Re-locate `usbd_bulk_init` and re-derive the offsets. |
| widen → ~83 MB/s at 16 KiB (or ~67 at 8 KiB) | Confirmed: the element size is the cap. Ship the host pipeline + this widen; then the 32 KiB variant needs buffers outside `.bss` (SHARERAM `0x73340000`) and is a separate change. |
| widen → ~67 MB/s | Confirmed, and the class is also paying a per-*call* cost on top of the element cost (our `DEV_WRITE` chunk is still 64 KiB). Then re-run with `ODJI_USB_XFER_CHUNK` matched to the element size. |
| widen → still ~31 MB/s | **Refuted.** The 63 µs is not the element completion but something per *transfer* that a bigger element does not amortise (e.g. the ZLP is per submission and the endpoint stalls until the host reaps). Next suspects: `wMaxPacketSize`, the 64-TRB endpoint ring, or the DWC3 event buffer. |
| widen → falls over / wedge | The element `{buf, cap}` layout is not what the queue path reads. Revert is impossible once wedged: re-run `s2_ap_bringup.py`. Budget one bring-up. |
| `cmp` differs | The larger element changes the framing the host sees. Stop; this is a correctness bug, not a throughput result. |

### 5.2 The measurement that decides the *next* step

If 16 KiB lands at ~83 MB/s, the remaining 12 % to the 94 MB/s asymptote is the
per-call cost of our 64 KiB `DEV_WRITE`; a 1 MiB chunk build
(`ODJI_USB_XFER_CHUNK=1048576`) should close it. If 16 KiB lands at 67, the
per-call cost is already visible and the chunk is the thing to raise. Either way
the *next* decision is made by the same two commands. All of these rates are
predictions from the third-party fit, not measurements.

---

## 6. Risks

1. **The write path is the one we patch, and a mistake wedges the AP.** The
   shape check is what makes this reviewable: it validates two config words,
   the element count, the `mp` array, every element pointer, and every `buf`
   pointer before the first write. If any of them is off, nothing is written.
   A wedge still costs a bring-up — the revert path only helps if the AP is
   alive.
2. **A widened element changes the host-visible framing.** The host sees fewer,
   larger short packets — that is the only wire-visible difference, and no
   descriptor changes. `streamraw`/`bench-async` handle any completion size and
   the daemon's `bulk_read_exact` does too, but any host code that assumed a
   2048-byte maximum would break. The daemon reads commands into
   `g_rx_buf[2048]`, so its reads stay at 2048 by construction.
   The class never derives the element from the buffer at queue time: the TRB is
   built from `[elem+0]` (buf) and `[elem+8]` (cap) in `usb_ep_alloc_request`
   (`0x5024 ldrd r1,r2,[r5]` / `0x502a str r1,[r0]`), and the completion path
   finds the element through `elem+0x20`/`req[1]`, not by subtracting `0x3c`
   from `buf`. The node base appears only in pool destroy.
3. **A teardown while widened is a stale record, not corruption.** See §4.1:
   the destructor receives the node base, so the `.bss` buffer is never freed,
   and `revert` refuses (status 9) once the class no longer matches. The
   practical rule is still "widen, bench, revert", because a record that
   outlives its class is only *detectable*, not *useful*.
4. **Overlap with the ring / D-cache track (same hook).** The replacement
   buffers live in the hook's `.bss` at `0x61180000`, inside MPU R4, which is
   normal non-cacheable memory. The ring track moves the I/Q ring to
   `0x73340000` and makes *that* region cacheable for the duration of a command;
   it does not touch R4, so the two changes do not alias. The widen build grows
   `.bss` from ~100 KiB to ~180 KiB (still inside the 256 KiB `HOOK_RAM`), which
   is the one thing the ring track must not assume is free.
5. **This is a RAM patch of stock state, not a stock-code change.** It survives
   until the next bring-up, exactly like the MPU/ITCM patches. That is the same
   contract as the rest of the hook, but it should be said in the daemon's
   bring-up notes if it ever ships.
6. **G3 is untested.** The images build (`s2_ap_hook_g3_pool.bin`,
   `s2_ap_hook_g3_wm1695_pool.bin`) and the code is target-independent, but the
   class layout was read from `0900` only. The report is the gate: run
   `pool` first on G3 and compare `delta`/`cfg`/`cap`.
7. **One unit.** Every hardware number here is from one N3. The 31 vs 30–32
   agreement is between two *different* units and two different codebases, which
   is why it is convincing, but the post-widen number is still a prediction.

---

## 7. What is proven, and what is only predicted

**Proven offline:**

* The stock class stores `(0x800, 5)` twice, allocates `0x83c`-byte nodes with
  the buffer at `node+0x3c`, and the write path copies and queues one element at
  a time (addresses in §1, reproducible with `sdr/m7usb/disasm.py`).
* `sdr/s2_ap_hook.c` builds for all three targets with the report (9,145 B),
  and with `ODJI_USB_POOL_WIDEN=1` (9,457 B text, 184,512 B `.bss` ending at
  `0x611ad0c0`, i.e. inside the 256 KiB `HOOK_RAM`);
  `bash sdr/build.sh` passes the whole host suite either way.
* `s2_usb3_ctl pool` builds and links freestanding for aarch64.

**Only predicted:**

* That widening to 8/16 KiB yields 67/83 MB/s. It is the third-party
  `47 µs + 9.2 ns/B` fit applied to our element size, anchored to our own
  measured 62.8 µs at 2 KiB.
* That the live 0900 image has the same container offset as the image read here
  (`class = dev - 0x1c`). The report prints `delta` so the first command
  settles it.
* That a 16 KiB element does not trip an endpoint limit (max transfer size,
  TRB length, event buffer). The TRB length field is 24 bits, so 16 KiB is
  well inside it, but it is not measured.

---

## 8. Reproduce the static work

```sh
# the live 0900 image, then the pool sites
python3 sdr/m7usb/disasm.py listing 0xa3cc 0xa4a0     # usbd_bulk_init / (0x800,5)
python3 sdr/m7usb/disasm.py listing 0x27bc6 0x27c00   # element_create 0x83c
python3 sdr/m7usb/disasm.py listing 0xab80  0xac20    # usbd_bulk_write loop
python3 sdr/m7usb/disasm.py listing 0x15254 0x152e0   # pool get / pool create
```

`disasm.py` hard-codes the `0800` plaintext path; point `AP_BIN` at the
`0900` image to reproduce the addresses above.
