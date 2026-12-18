# Sparrow2 capture throughput and measured transport limits

**18 December 2026.** See the [external G3 TX buffer measurements](usbdev-bulk-pool.md#external-g3-throughput-measurements).
Keep synthetic transfer rates, delivered FM samples and live video separate
when comparing the wider route below.

**16 December update.** Sections 10–13 cover the later G3 measurements.
The original 25 MB/s model below describes a single-transfer baseline.
The reported peak of 58.66 MB/s on the wider live route still falls
short of 61.44 MB/s. Validate each route separately on N3.
The 16-byte run statistics in §13 require a matched bench build.
Normal builds send and read only the advertised raw payload.
See [N3 field accounting](n3-bench.md) for decoder-side limits.

**Scope:** the AP Cortex-M7 (`SDRAP`, zv300/zv902) and its `usb0bulk10` bulk
pipe (`2ca3:1020`, iface 10, EP `0x0b` OUT / `0x8b` IN), which is the only
path by which raw I/Q or phase data leaves the radio die.

Companion: [`rxdfe-and-iq-streaming.md`](rxdfe-and-iq-streaming.md) (what the
dump engine produces), [`analog-intake-chroma-snr.md`](analog-intake-chroma-snr.md)
§11–§17 (what the demod costs), [`cpu-budget-and-fast-path.md`](cpu-budget-and-fast-path.md)
(where the A55 budget goes).

---

## 0. TL;DR

* The link **is** SuperSpeed. The host enumerates `2ca3:1020` at **`5000M`**
  (`findings/FINDINGS_LOG.md`, `findings/LEXICON.md`) `[measured]`.
* Three independent AP→host paths — `CMD_READ_MEM`, `CMD_BENCH_TX`,
  `CMD_IQ_STREAM_RAW` — all land at **25.5–27.5 MB/s** `[measured]`. That is
  **~5 % of the 500 MB/s a Gen1 link can carry**, and it is the *same* number
  for a path that reformats nothing. So the wall is in the transfer machinery,
  not in the demod, not in the DFE, and not in the link rate.
* The 25.5 MB/s figure is **2.45 ms per 64 KiB transfer**. Both ends issue one
  transfer at a time: the host with a blocking `USBDEVFS_BULK` ioctl
  (`sdr/s2_usb3_ctl.c:365`), the AP with a sequential `DEV_WRITE` loop
  (`sdr/s2_ap_hook.c:900`).
* Two explanations survive, and **one cheap experiment separates them**:
  * **(A) per-transfer cost** — a fixed ~2.3 ms of round trip + task wakeup +
    one request slot per 64 KiB. Then *bigger chunks* and/or *more in flight*
    wins, up to the link.
  * **(B) per-byte cost** — the class copies every byte out of uncached
    SHARERAM before DMA (`memcpy` at `ap_bllk.bin 0xa8c4`). Then neither chunk
    nor depth helps; only zero-copy or cacheable memory does.
  * **The discriminator:** sweep the chunk size at depth 1. (A) predicts
    26 → 50 → 89 → 145 → 213 MB/s for 64 KiB → 1 MiB. (B) predicts ~26 MB/s
    flat. One command; no stock firmware change (the AP hook needs the 1 MiB
    build, which is one macro).
* **Top three changes to try, in order** (details in §4, plan in §7):
  1. **Chunk 64 KiB → 1 MiB** on the raw path (our code, one macro).
     `[estimate]` 26 → **~210 MB/s** if (A), **~26 MB/s** if (B).
  2. **Depth-N URB pipeline** on the host (new tool, no firmware change).
     `[estimate]` 53 / 106 / 213 MB/s at depth 2 / 4 / 8 **if** the 2.3 ms is
     host-side gap; nothing if the AP is the serialiser.
  3. **Zero-copy the class ring** (AP side): let the bulk class DMA the
     caller's buffer instead of `memcpy`-ing into its ring. `[estimate]`
     removes (B) entirely; combined with (1) the ceiling becomes the link.
* **Update (2026-12-15, §13):** the pool-widen build (`ODJI_USB_POOL_WIDEN=1`,
  `pool widen 16384`) lifts the live route 16 → **44–59 MB/s** and the bare pipe to
  **91–94 MB/s** `[measured]`. Instrumented stream-loop stats show the ring never
  starves (wait ≈ 0–2 ticks): the ~55 live-route cap is the send loop, not ring
  supply, slice size or agent contention. 61.44 (bw=4 continuity) still not reached;
  levers ranked in §13.5.

---

## 1. What is actually measured

| Path | Bytes | Time | Rate | Source of the number |
|---|---:|---:|---:|---|
| `CMD_READ_MEM` | — | — | **27.37 MB/s** | `rxdfe-and-iq-streaming.md` §1.2 `[measured]` |
| `CMD_BENCH_TX` (N3) | 8 MiB | — | **25.60 MB/s** | ibid. `[measured]` |
| `CMD_BENCH_TX` (G3) | 8 MiB | 291.2 ms | **27.47 MB/s** | ibid. §1.2 `[measured]` |
| `CMD_IQ_STREAM_RAW` (G3) | 8 MiB | 313.5 ms | **25.52 MB/s** | ibid. §1.6 `[measured]` |
| `CMD_IQ_STREAM_I8` | — | — | 6.01–8.23 MB/s | ibid. §3 `[measured]` |
| AP8 demod stream | — | — | 2.8–3.0 MB/s | `analog-intake-chroma-snr.md` §15 `[measured]` |

Two things follow immediately and neither is obvious from the raw numbers:

1. **The demod and the DFE are not what cap the fast paths.** `CMD_BENCH_TX`
   streams with `usb_send_all()` and no per-sample work at all
   (`sdr/s2_ap_hook.c:1127-1141`), and it hits the same 25–27 MB/s as the raw
   streamer. The three fast paths differ in everything *before* the class
   (`READ_MEM` walks a caller-chosen address, `BENCH_TX` a fixed one,
   `STREAM_RAW` a DMA ring) and agree afterwards, so the common cost is in
   the bulk class / DWC3 transfer machinery — which includes the per-byte
   copy of §2.2(d), so "the class" is not necessarily "the wire".
2. **The slow paths are slow for a different reason.** The I8 and AP8 paths
   do per-sample work on the M7 and are compute-bound at 3–8 MB/s (§15 of the
   intake document: removing *all* arithmetic only buys 1.4×). Do not confuse
   the two walls. This document is about the 25 MB/s one.

### 1.1 The arithmetic that matters

```
8 MiB / 313.5 ms            = 25.52 MB/s                    [measured]
64 KiB / 25.52 MB/s         = 2.446 ms per 64 KiB transfer   [derived]
64 KiB at 5 Gbps payload    = 131 us      (5 Gbps x 8/10 = 500 MB/s)
utilisation                 = 131 / 2446 = 5.4 %             [derived]
```

The pipe is idle ~95 % of the time. A busy 5 Gbps pipe cannot produce
25 MB/s; a pipe with **one transfer in flight and ~2.3 ms of per-transfer
overhead** produces exactly that.

### 1.2 Both ends are serialised — this is in *our* code, not a guess

* Host: `bulk_xfer()` is `USBDEVFS_BULK` (`sdr/s2_usb3_ctl.c:365-370`), which
  submits one URB and blocks until it completes. `bulk_read_exact()` then
  loops 64 KiB at a time (`:372-387`). Depth = 1, by construction.
* AP: `usb_send_all()` calls `DEV_WRITE()` and only advances when it returns
  `> 0`; on 0 it sleeps a full tick (`sdr/s2_ap_hook.c:900-920`). Depth = 1
  at the API level, by construction.
* The daemon's `bulk_xfer()` / `bulk_read_exact()` in `sdr/s2_sdr_daemon.c`
  are the same pattern, so the *streaming* path the analog decoder uses has
  the same depth-1 shape.

So even before reading the firmware, the measured number is the *expected*
number for a depth-1 pipeline with ~2.3 ms of per-transfer cost. The firmware
question is what that 2.3 ms is made of.

---

## 2. The stock AP firmware: the USB stack, with addresses

> **Image and version caveat.** The offsets below are from
> `artifacts/sparrow2-plaintext/ap_bllk.bin` (330,212 B), an **N3 `zv300`**
> build (`zv300_gls` strings). It is *not* fw 01.00.0900: the
> `do_system_init` table word at `0x890` is `0x0000080a`, where 0900 has
> `0x00028781` (the hook's patch site, `sdr/s2_ap_hook.c:61`). The USB code
> is CherryUSB + the vendor DWC3 port and is version-stable in shape, but
> **re-locate every address in the live image** with
> `sdr/m7usb/disasm.py str <substring>` before trusting it. The recipe is in
> §2.3.

### 2.1 The stack is CherryUSB `f_bulk` on a Synopsys DWC3 core

String table evidence (all in the same image): `usb%dbulk%d` @ `0xa6d0`,
`bulk internal sema` @ `0xa3f0`, `usb0bulk10` naming, `f_bulk.c` path @
`0xa938`, `dwc3` @ `0x114dc`, `ERROR:this is not a DesignWare USB3 DRD Core`
@ `0x11338`, `INFO:usb%d: conndone speed %d` @ `0x12108`.

### 2.2 The five code sites that decide throughput

**(a) One 16-byte TRB per transfer segment — `0x11ad0`**

`dwc3_gadget_prepare_one_trb` writes exactly one TRB per call:

```
0x11af4  str  r2, [r0]        ; trb->bpl  = buffer
0x11af6  str  r1, [r0,#4]     ; trb->bph  = 0
0x11b00  str  r3, [r0,#8]     ; trb->size = length   (24-bit)
0x11afc  movw r1, #0x401
0x11b02  orr  r4, r4, r1
0x11b06  str  r4, [r0,#0xc]   ; ctrl = 0x401 | extra      (HWO)
0x11b0a  orr  r1, r4, #4
0x11b0e  str  r1, [r0,#0xc]   ; chained  -> |0x004       (CHN)
0x11b12  movw r1, #0x802
0x11b16  orr  r4, r4, r1
0x11b1a  str  r4, [r0,#0xc]   ; last     -> |0x802       (LST|0x800)
```

So the driver's own encoding is `ctrl = 0xC05` for a chained TRB and
`0xC03` for the last one. `sdr/m7usb/trb.c` reproduces that verbatim and
`test_trb.c` pins it. The enqueue index is a **u8** at `ep+0x74` (`0x11ae0`,
`0x11af0`), so the ring can never exceed 256 TRBs.

**(b) 64 TRBs per endpoint, 1024-byte max packet, 15 streams — `0x1287c`**

Per-endpoint allocation, `dwc3_alloc_trb_pool`-equivalent:

```
0x128c8  ldr  r0, [r6,#0x2ac]          ; dwc->regs
0x128cc  movw r1, #0xc800
0x128d0  add  r1, r1, r5, lsl #4       ; + epnum*0x10
0x128d6  str  r0, [r4,#0x50]           ; ep->regs = DEPCMD block
0x1290e  movw r0, #0x400
0x12912  strh r0, [r4,#0x20]           ; maxpacket      = 1024
0x12914  strh r0, [r4,#0x1e]           ; maxpacket_limit= 1024
0x12916  movs r0, #0xf
0x12918  strh r0, [r4,#0x22]           ; max_streams    = 15
0x1296e  ldrh r0, [r4,#0x9e]           ; trb count override
0x12974  movs r0, #0x40                ; default 64
0x1297a  lsls r0, r0, #4               ; 64 * 16 = 1024 bytes
0x1297c  bl   0x3413c                  ; alloc -> ep->trb_pool
```

The hardware *can* do 1024-byte packets, 15 bulk streams and a 64-deep TRB
ring. **None of that is the limit today** — it is headroom that is not being
used.

**(c) Three small DMA buffers, 512/512/1024 bytes — `0x126c2`**

```
0x126c2  mov.w r7, #0x200
0x126c8  bl    0x350da                 ; alloc 512
0x126cc  str   r0, [r4,#0x14]          ; buf A (512)
0x126e0  lsls  r0, r7, #1              ; 1024
0x126e6  str   r0, [r4,#0xc]           ; (second buffer)
```

If the 512-byte buffer at `ep+0x14` is the event ring, that is 32 16-byte
events — small, and a 64 KiB transfer split into 64 TRBs would generate up
to 64 completion events. Whether that actually back-pressures the endpoint
depends on whether the driver interrupts per TRB or per transfer, which is
the next thing to read (§9) if the chunk experiment shows a per-transfer
cost.

**(d) The bulk class copies every byte — `0xa780`..`0xa906`**

This is the one that decides hypothesis (A) vs (B). `usbd_bulk_write`:

```
0xa868  ldr  r0, [r4,#0x30]      ; data->in_buf (ring backing store)
0xa86a  cbz  r0, -> -2
0xa86c  ldrd r1, r0, [r4,#0x34]  ; ring head/tail
0xa876  cmp  r0, r1
0xa878  beq  0xa892              ; ring EMPTY -> start a transfer
0xa87a  ldrd r1, r2, [r5,#4]     ; req.buf, req.len
0xa880  bl   0xcbf0              ; ring_write(...)          <-- enqueue only
...
0xa892  (ring empty path)
0xa898  udiv r1, r0, #1000       ; timeout = len/1000 ms
0xa8a0  bl   0x13e70             ; mutex take
0xa8be  ldr  r1, [r7]            ; request buffer
0xa8c2  mov  r2, r6              ; n = min(req_limit, len)
0xa8c4  bl   0x1570              ; memcpy(buf, src, n)      <-- COPY
0xa8f4  bl   0xcb94              ; ring_write(ring, src+n, len-n)
```

Two consequences:

* The "zero-copy" `CMD_IQ_STREAM_RAW` is zero-copy only in the sense that the
  M7 does no *per-sample* work. The bytes are still copied once, from
  `0x731d8000` (uncached SHARERAM, MPU R12) into the class' ring buffer.
* When the ring is empty the first `min(req_limit, len)` bytes go through a
  `memcpy` into the *request* buffer, and the remainder into the ring. So a
  single big `DEV_WRITE` does one copy of everything, split across two
  destinations. **The cost is per byte, and it is a memcpy.**

That makes (B) a live hypothesis, not a strawman. And it fits the fact that
*all three* measured paths read from the same uncached region
(`CMD_BENCH_TX` defaults `src = IQ_DUMP_DST = 0x731d8000`,
`sdr/s2_ap_hook.c:1133`), so we have **no measurement of this pipe with a
fast source**. That is a real gap in the evidence base, and §7 closes it.

**(e) The endpoint descriptor advertises 512-byte packets — `0x376cc`**

The composite descriptor is synthesised at runtime (there are no static
endpoint descriptors in the image). The two bulk endpoints get:

```
0x376cc  mov.w r0, #0x200
0x376e2  strh  r0, [r4,#4]       ; wMaxPacketSize = 512   (OUT)
0x37708  mov.w r1, #0x200
0x37710  strh  r1, [r0,#4]       ; wMaxPacketSize = 512   (IN)
0x3773c  bl    0xa584            ; usbd_bulk_init(...)
```

On a SuperSpeed link a bulk endpoint's `wMaxPacketSize` is **1024** by
specification. This device reports 512 while running at `5000M`. The DWC3
driver will therefore program `DEPCFG` with a 512-byte max packet
(`min(desc, maxpacket_limit)` against the 1024 limit from (b)), and the host
will use a 512-byte `maxp` for the pipe. That is a real, citable defect and a
one-constant fix, but on its own it is a ~2× lever at most, not a 20× one.

### 2.3 Re-locating these sites in the live image

The tool is `sdr/m7usb/disasm.py` (needs `python3-capstone`):

```sh
python3 sdr/m7usb/disasm.py str "trb pool"        # -> pool alloc site
python3 sdr/m7usb/disasm.py str "usb%dbulk%d"     # -> f_bulk init
python3 sdr/m7usb/disasm.py str "missing wMaxPacketSize"
python3 sdr/m7usb/disasm.py xref 0x<addr>         # who references a string
python3 sdr/m7usb/disasm.py listing 0x1287c 0x129c0
```

It resolves Thumb `ADR` and `LDR (literal)` targets and reports literal-pool
words, which is what it takes to walk this image: the code is interleaved
with string and constant pools, so a naive linear sweep drifts.

---

## 3. Two hypotheses, and the arithmetic of each

Let `L` = per-transfer cost that is not wire time, `W = chunk / link`,
`d` = transfers in flight.

| Model | Throughput | Fitted to the measurement |
|---|---|---|
| (A1) `L` is *serialised* CPU/scheduling work | `chunk / (L + W)` — **independent of `d`** | `L = 2.29 ms` |
| (A2) `L` is *latency* that overlaps the wire | `min(link, d·chunk / (L + W))` | same `L` |
| (B) cost is per byte (memcpy) | `~25 MB/s` regardless of `chunk`, `d` | the copy rate *is* 25 MB/s |

(A1) and (A2) are the same `L` with different overlap semantics, which is
exactly the question "is the AP busy, or is the AP idle waiting for the
host?" — and the depth sweep answers it.

Model output (`sdr/m7usb/test_trb.c`, chunk 64 KiB, `L`=2.29 ms fitted,
link 400 MB/s `[estimate]`):

```
  depth   serialised   overlapped
      1        26 MB/s       26 MB/s
      2        26 MB/s       53 MB/s
      4        26 MB/s      106 MB/s
      8        26 MB/s      213 MB/s
     16        26 MB/s      400 MB/s

  chunk sweep at depth 1
    65536 B     163 us       26 MB/s
   131072 B     327 us       50 MB/s
   262144 B     655 us       89 MB/s
   524288 B    1310 us      145 MB/s
  1048576 B    2621 us      213 MB/s
```

These are **predictions**, not measurements. Their only job is to be wrong in
a way that tells us something. `test_urbq.c` reproduces both columns with a
discrete-event simulation of the same submit/reap discipline, so the model is
not just algebra fitted to itself.

---

## 4. Loopholes, ranked by expected gain / risk

| # | Change | Where | Expected | Risk |
|---|---|---|---|---|
| 1 | **Chunk 64 KiB → 1 MiB** on the raw path | our hook (`ODJI_USB_XFER_CHUNK`) + host tool | 26 → **~210 MB/s** if (A1); flat if (B) | **low** — one macro, no stock code touched, revert = rebuild |
| 2 | **Depth-N URB pipeline** (8–16) | host tool only | ×2–×8 **iff** (A2); zero if (A1)/(B) | **low** — host-only, no device change |
| 3 | **Zero-copy the class ring** (DMA the caller's buffer) | stock `f_bulk` write path `0xa8c4` | removes (B); ceiling becomes the link | **high** — patching stock code in a volatile hook, and the buffer must be DMA-able/uncached (SHARERAM is) |
| 4 | **`wMaxPacketSize` 512 → 1024** | stock descriptor synthesis `0x376cc`/`0x37708` | ~1.3–2× on the wire if per-packet overhead dominates | **medium** — descriptor must stay self-consistent or the host refuses to configure |
| 5 | **Burst / `max_burst` in `DEPCFG`** | `dwc3_gadget_ep_enable` | up to 16 packets per burst; matters only once 1 and 3 are in | **medium** — needs the SS companion descriptor to match |
| 6 | **Bulk streams** (15 already allocated at `0x12916`) | stock DWC3 + a kernel driver | 15 independent rings, hides latency completely | **high** — `usbfs` cannot submit streams; needs a real kernel driver |
| 7 | **Isochronous** | — | **do not** — no retry, 3× packet overhead on SS, and the data is already framed by the DFE | n/a |
| 8 | **Cacheable alias for SHARERAM** | MPU | would make (B) disappear for any copy | **high** — the region is shared with L1C/CP/DSP; a cacheable alias risks coherency faults on a co-processor ring. Prefer 3. |
| 9 | **Second bulk endpoint / interface** | descriptor table | two pipes share one link; helps only if a single pipe cannot saturate | **medium** — the composite descriptor is generated, so it is editable, but the host side must learn the new EP |

The ranking is deliberately conservative: 1 and 2 are experiments we can run
tomorrow with binaries we already build, 3 is the change that actually
removes a copy, and 4/5 are cheap once we know which model we are in.

### 4.1 What is *not* a loophole

* **`LDMIA` into registers on uncached SHARERAM returning zeros**
  (`analog-intake-chroma-snr.md` §15). This is a *read* path problem and it
  does not touch the 25 MB/s wall: the raw streamer never loads samples into
  registers, it hands the pointer to the class. Do not spend bench time here.
  (The likely cause is that the M7 treats the region as Device memory where
  only word-sized accesses are architecturally guaranteed; a 16-byte load
  into registers can be split into beats the interconnect drops, whereas
  `memcpy` uses `LDR`/`STR` word pairs the compiler emitted and those work.
  That explanation is `[estimate]` — it needs an MPU `TEX/C/B` read plus a
  disassembly of the two loops to confirm, and it is not on the critical path
  for throughput.)
* **More DFE bandwidth.** The DFE already produces 245 MB/s at bw=4/2 chains
  `[measured]`. It is 10× ahead of the link. It is not the problem.
* **`bw=3` to halve the byte rate.** It halves the *payload*, which helps the
  demod path, but it does not raise the link, and it already loses PAL lock
  (§11 of the intake document).

---

## 5. The architectural conclusion, stated plainly

At 15.36 MSPS with 16-bit I/Q per antenna the DFE produces **122.9 MB/s**
(one antenna, 8 B/sample). Even a *perfect* 5 Gbps pipe (500 MB/s payload,
~400 MB/s realistic `[estimate]`) would be tight, and today's 25 MB/s is 5×
short of even one antenna.

So no amount of USB tuning makes `bw=4` 16-bit I/Q realtime. What USB tuning
*can* do is make the **1-byte-per-sample** paths comfortable:

| Payload | Rate | Fits in 25 MB/s? | Fits in 100 MB/s? |
|---|---:|---|---|
| 15.36 MSPS × 1 B (phase) | 15.4 MB/s | **yes, barely** | yes |
| 7.68 MSPS × 1 B | 7.7 MB/s | yes | yes |
| 15.36 MSPS × 8 B (I/Q) | 122.9 MB/s | no | no |
| 7.68 MSPS × 8 B | 61.4 MB/s | no | **yes** |

The M7 can currently only produce ~5 MSPS of phase bytes (`analog-intake`
§15.1), so today the *compute* is the binding constraint on the phase path,
not USB. That is why the two workstreams are independent: fixing USB makes
`bw=3` I/Q (61 MB/s) reachable and gives the phase path headroom; fixing the
discriminator makes realtime phase possible. Both are needed for a realtime
picture, and USB is the cheaper of the two to move.

---

## 6. Prototype code on this branch

| File | What it is |
|---|---|
| `sdr/m7usb/trb.h` / `trb.c` | DWC3 TRB encoding (matching `0x11ad0` exactly) + TRB ring with a no-overwrite invariant + the throughput model |
| `sdr/m7usb/test_trb.c` | host unit tests: encoding, ring wrap, refuse-to-overwrite, model fits the measurement |
| `sdr/m7usb/urbq.h` / `urbq.c` | depth-N bulk-IN pipeline state machine (the host-side change), hardware-free |
| `sdr/m7usb/test_urbq.c` | queue invariants + discrete-event simulation that independently reproduces the model |
| `sdr/m7usb/s2_usb_bench.c` | freestanding aarch64 tool: `--mode bench\|streamraw\|read --depth N --chunk S`, prints MB/s |
| `sdr/m7usb/disasm.py` | the AP-image string/xref/listing helper used for §2 |
| `sdr/s2_ap_hook.c` | `ODJI_USB_XFER_CHUNK` macro (default 65536, override to 1048576) |

Build and test:

```sh
cd sdr/m7usb
gcc -O2 -Wall -Wextra -I. trb.c  test_trb.c  -o /tmp/t1 && /tmp/t1
gcc -O2 -Wall -Wextra -I. urbq.c trb.c test_urbq.c -o /tmp/t2 && /tmp/t2

# M7 sanity (the TRB code must stay freestanding)
arm-none-eabi-gcc -mcpu=cortex-m7 -mthumb -Os -ffreestanding -fno-builtin \
    -Wall -Wextra -c trb.c -o /tmp/trb_m7.o

# the bench tool (same flags as sdr/build.sh's aarch64 client)
clang --target=aarch64-linux-gnu -mcpu=cortex-a53 -O2 -Wall -Wextra \
  -fno-stack-protector -nostdlib -nostdinc -fno-builtin -static \
  -Wl,--build-id=none -Wl,-z,noseparate-code -Wl,-z,max-page-size=4096 \
  -o s2_usb_bench s2_usb_bench.c
```

The two hook variants for the chunk experiment:

```sh
cd sdr
arm-none-eabi-gcc -mcpu=cortex-m7 -mthumb -Os -ffreestanding -fno-builtin -nostdlib \
  -Wall -Wextra -T s2_ap_hook.ld s2_ap_hook.c fm_fe_m7.c -o s2_ap_hook.elf
arm-none-eabi-gcc ... -DODJI_USB_XFER_CHUNK=1048576u ... -o s2_ap_hook_1m.elf
```

---

## 7. Bench plan for tomorrow

Prerequisites: goggles on the bench, `s2_ap_bringup.py` completed, the daemon
**stopped** (it owns the interface — `s2_usb3_ctl` and `s2_usb_bench` both
need iface 10 to themselves), and the VTX on so the DFE has a signal (the raw
streamer does not care about the content, but `streamraw` needs the dump
engine armed).

### Step 0 — record the baseline and the pipe's max packet

```sh
lsusb -t | grep -i -A1 2ca3          # expect 5000M
lsusb -v -d 2ca3:1020 2>/dev/null | grep -B2 -A8 "bInterfaceNumber *0x0a"
#   record: bcdUSB, wMaxPacketSize, bMaxBurst, bmAttributes
```

If `wMaxPacketSize` is `0x0200` on a `5000M` link, §2.2(e) is confirmed
statically and item 4 in §4 becomes a concrete edit.

### Step 1 — chunk sweep (decides A vs B). **Run this first.**

```sh
# 64 KiB baseline, the number every earlier doc used
./s2_usb_bench --dev /dev/bus/usb/002/005 --mode bench --addr 0x731d8000 \
               --bytes 0x800000 --chunk 65536  --depth 1
# 1 MiB
./s2_usb_bench --dev /dev/bus/usb/002/005 --mode bench --addr 0x731d8000 \
               --bytes 0x800000 --chunk 1048576 --depth 1
```

The hook must be the `ODJI_USB_XFER_CHUNK=1048576` build for the second one;
otherwise `usb_send_all()` re-splits to 64 KiB and nothing changes (that
would look like "per-byte cost" and be a false negative — check the build).

**Decision:**

| 64 KiB | 1 MiB | Conclusion | Next |
|---:|---:|---|---|
| ~26 | ~26 | per-byte cost (B) | go to step 3 |
| ~26 | >80 | per-transfer cost (A1) | step 2 then 4 |
| ~26 | ~50 | partially amortised | step 2 |

### Step 2 — depth sweep (decides A1 vs A2)

```sh
for d in 1 2 4 8 16; do
  ./s2_usb_bench --dev /dev/bus/usb/002/005 --mode bench --addr 0x731d8000 \
                 --bytes 0x800000 --chunk 65536 --depth $d
done
```

Flat across depth ⇒ the AP is the serialiser (A1): spend the time on the AP,
not the host. Rising ⇒ the pipe was idle waiting for the host (A2) and the
fix is free.

### Step 3 — fast-source control (only if step 1 says "per-byte")

`CMD_BENCH_TX` takes the source address in `a1`, so this needs no rebuild.
Read from the hook's own SRAM (`.bss` at `0x61180000`, 100 KiB) instead of
uncached SHARERAM:

```sh
./s2_usb_bench --dev ... --mode bench --addr 0x61180000 --bytes 0x18000 --chunk 0x4000
./s2_usb_bench --dev ... --mode bench --addr 0x731d8000 --bytes 0x18000 --chunk 0x4000
```

* SRAM ≫ SHARERAM ⇒ the uncached read is the wall: the fix is zero-copy DMA
  from SHARERAM (§4 item 3), not a faster memcpy.
* Both ~25 MB/s ⇒ even on-chip SRAM cannot feed this pipe, and the wall is in
  the class/DWC3 machinery itself.

**Do not** point `--addr` at AP DTCM (`0x20000000`): DTCM is not on the AXI
bus, so if the class ever takes the zero-copy path the DMA will fault. It is
the one address that could hang the AP.

### Step 4 — the real streamer, with the winning parameters

```sh
# zero-copy raw I/Q, 8 MiB, 1 MiB chunks, 8 deep
./s2_usb_bench --dev ... --mode streamraw --bytes 0x800000 --chunk 1048576 \
               --depth 8 --ant 0x04 --bw 4 --tap 1
```

Then re-run the analog decoder with the daemon and see whether `in_mbps` in
`analog.status` moves off 2.8–3.0. That number is *demod*-bound, so expect it
to stay put until the discriminator work lands — the point of the exercise is
that it should stop being *USB*-bound.

### Step 5 — only if step 1 shows per-transfer cost: max packet

Patch `0x200 → 0x400` at the two descriptor sites (`0x376cc`, `0x37708` in
the reference image; re-locate in the live one), rebuild the hook, and repeat
step 1. Watch for the host refusing to configure — a mismatched SS companion
descriptor fails enumeration, so keep the old hook image to hand.

### Expected numbers, all in one place

| Scenario | 64 KiB | 1 MiB | Basis |
|---|---:|---:|---|
| Today | 26 | 26 | `[measured]` |
| (A1) per-transfer cost, chunk fixed | 26 | ~210 | `[estimate]`, model §3 |
| (A2) host latency, depth 8 | 213 | ~400 | `[estimate]`, model §3 |
| (B) per-byte copy | 26 | 26 | `[estimate]`, follows from `0xa8c4` |
| (B) + zero-copy | link-bound | link-bound | `[estimate]` |

---

## 8. What we need on the bench

1. **The goggles, booted, with `s2_ap_bringup.py` run** and iface 10 free.
2. **Root on the E3T** (the tools need `/dev/bus/usb/...` write access and
   `USBDEVFS_CLAIMINTERFACE`).
3. **A VTX on** at a known channel, so the dump engine produces samples.
   Any level works — the throughput number does not depend on signal quality,
   but `streamraw` will not arm without the DFE running.
4. **`lsusb -v` output for `2ca3:1020` iface 10** captured to a file, so the
   descriptor question (§2.2(e)) is settled from the host side rather than
   inferred.
5. **Ten minutes of `dmesg`** around a failed run, if anything wedges. The
   known wedge is `bw=3` → `bw=4` (`analog-intake` §11.2) and a dead hook
   after a client disconnect (§13.3); both need a fresh bring-up, so budget
   for two bring-ups per session.

## 9. Open questions this document does not answer

* Whether the DWC3 driver interrupts per TRB or per transfer — decides whether
  the 32-event buffer (§2.2(c)) back-pressures a 64-TRB transfer. Read
  `dwc3_gadget_kick_transfer` (`0x11be0`) next.
* Whether `f_bulk`'s ring size is the 2048 bytes hinted at by
  `0x126c2`/`0xa610`, or larger. If it is 2 KiB, the chunk experiment will
  show a *staircase*, not a clean (A)/(B) split, because a 1 MiB
  `DEV_WRITE` becomes 512 ring writes.
* Whether a cacheable alias for `0x73000000` exists at all. The MPU region
  the hook installs (R12, `RASR=0x1308002b`) is normal memory, non-cacheable;
  adding a cached alias would need a second region and a coherency story with
  L1C, which is why §4 item 8 is ranked low despite being the cleanest fix
  for (B).

---

## 10. Firmware read: the on-device reader already runs a 32-deep pipeline (2026-12-15)

> **Status:** ⚠️ firmware observation, not a bench measurement. This does not
> replace §7 — the depth sweep is still the direct hardware test — but it removes
> the doubt about whether depth-N is *the* mechanism the silicon supports.

Reading the unit's own on-device analog-reader firmware (the stock receiver's USB
path, from the device's binaries) settles the shape of the fix without a bench run.
The reader does **not** use a depth-1 blocking read. It:

- allocates **32 USB transfer slots**, each a **64 KiB** buffer;
- submits **all 32** up front (`USBDEVFS_SUBMITURB`);
- reaps them **one at a time** (`USBDEVFS_REAPURB`), hands each buffer to the
  decoder, then **resubmits the same slot immediately**, so 32 transfers are always
  in flight (2.1 MiB outstanding).

At 64 KiB × 1000 frames/s the stream it sustains is **~32.768 MB/s** — above the
25.5–27.5 MB/s depth-1 wall measured in §1. That is only possible if the per-transfer
cost is *latency that overlaps the wire* — hypothesis **(A2)**, §3 — and it is exactly
loophole **#2** (depth-N pipeline), §4. The depth-1 number in §1 is therefore a
property of *our* `bulk_read_exact()` discipline, not of the pipe or the link.

Two consequences for this document's plan:

- **§7 step 2 (depth sweep) is now a confirmation, not an exploration.** The
  prediction table (§3) says depth 2/4/8 → 53/106/213 MB/s under (A2); the
  firmware shows the vendor already relies on this. Run the sweep to pin the
  numbers on our tooling, not to discover the mechanism.
- **The lever is route-specific.** The reader takes I/Q straight from the radio
  die; it has no M7 demod in the path. On the `ap8` route the ceiling is the M7
  (upstream of USB), so depth-N cannot lift it — see
  [analog-intake §18](analog-intake-chroma-snr.md). Depth-N pays off on the
  **host routes**, where the payload (`host16raw`, 61.44 MB/s) is USB-bound *at*
  the wall.

The exact slot count and buffer size are firmware observations on this unit/build;
they are evidence for the mechanism, not a prescription — the right depth for our
tooling is whatever §7 step 2 measures.

---

## 11. Bench: agent contention, a DFE-source-limited host route, and the ap8 wedge (2026-12-15)

> **Status:** ⚠️ bench observation on this unit/build, **no VTX**, `dji_sdrs_agent`
> stopped unless noted. These are the conditions under which the §7 step-2 depth sweep
> was *attempted*; they show why the sweep must be re-run **with a VTX** before any
> depth conclusion is drawn.
>
> **Superseded in part by §12 (same day):** items 2 and 4 were measured with
> `sdr/m7usb/s2_usb_bench`, which wedges the endpoint on every run (it breaks out of
> its REAPURB loop without discarding outstanding URBs). Re-run through `s2_usb3_ctl`'s
> async path, the host route is **not** source-limited to 32 KiB bursts and the ap8
> bench **is** usable. Item 1 (agent contention) and item 3 (stock pool `can_widen=0`)
> stand.

`e3t_zv902` build `38460` (SN `753XM747026X2U`), dump engine self-armed by the hook
(`run_iq_stream_raw` / `run_iq_demod_s8`), quiet ring `0x73340000` / `0x78000`.

1. **The stock agent contends for the dump engine.** `streamraw` depth-8, 1 MiB:
   **0.07 MB/s** with the agent running (5 s idle timeout, ~0.4 MiB) vs **23.54 MB/s**
   with it stopped (1 039 808 B in 42 ms). The agent reprograms the dump engine
   underneath a running stream, so every throughput experiment must
   `stop dji_sdrs_agent` first. This is contention, not the agent feeding the DFE.

2. **Without a VTX the DFE produces far below its bw=4 rating, so the host route is
   source-limited, not USB-limited.** `streamraw` (host16raw, bw=4, 61.44 MB/s rating),
   agent stopped: depth-1 completes 4 MiB cleanly at **8.17 MB/s**; depth 8 and 32 each
   stall after ~3.5 MiB on the 5 s idle timeout. `high_water` reaches the target depth
   in every run, so host-side pipelining is fine — the *producer* stops. The DFE
   delivers ~8–23 MB/s on noise I/Q, below both the 61.44 MB/s rating and the ~30–32
   MB/s device cap, so depth-N cannot lift what the source cannot feed. **A USB-bound
   depth sweep needs a VTX** (a locked DFE at full rate), per §8 item 3.

3. **The device-side pool cap is confirmed stock and non-widenable.** `pool report`:
   `cfg0=2048/5` (5 × 2 KiB = 10 KiB), `can_widen=0 widened=0` on this G3 build. The
   ~30–32 MB/s device cap noted at the pool comment (s2_ap_hook.c lines 1129–1148) is
   therefore hard; depth ≥ 8 is required to approach it, and only against a VTX-fed DFE.

4. **The `ap8` demod bench is not yet a usable throughput instrument on this build.**
   Uncached (`--a3 0`; payload from `.bss` SRAM `0x61180000`): returns only **14 808 B
   in 60.6 ms** — the ~60 ms is consistent with the handler's 2000-stall `avail`
   timeout, i.e. the DFE write pointer stalls after ~14 KiB — then the hook wedges
   (rc=-75). The D-cache variant (`--a3 0x2000000`; payload from SHARERAM
   `IQ_FRAME_BUF`): de-enumerates the AP entirely (0 B, `2ca3:1020` → BootROM
   `2ca3:0040`) after ~145 ms. The daemon's ap8 route historically reaches ~5 MB/s, so
   the route works under the daemon's D-cache discipline; the bench tool's D-cache path
   crashing is a build-specific open question, and the uncached path's early stall is
   consistent with the SRAM-source `DEV_WRITE` give-up seen on `CMD_BENCH_TX`
   (`0x61180000` → 8 192 B vs SHARERAM → 131 072 B, itself racy).

**Consequence for §7 step 2 and the [analog-intake §18.4](analog-intake-chroma-snr.md)
falsification:** both the host-route depth sweep and the ap8 sweep are **blocked on a
VTX**. Without one the DFE is the limiter, and neither sweep measures the USB/device
behaviour they are meant to measure.

---

## 12. Depth-N pipeline verified — the §11 "source-limited / ap8 wedge" was a `s2_usb_bench` artifact (2026-12-15)

> **Status:** ✅ bench observation on this unit/build. VTX ON (Raceband 1, 5658 MHz),
> but signal weak at measurement time (RXDFE rms ~1.5k vs ~15–19k earlier the same day;
> best chain varies) — the dump engine digitises regardless, so the depth conclusions
> hold. `dji_sdrs_agent` stopped. Every run goes through **`s2_usb3_ctl`'s async path**
> (`bench-async`, `streamraw … async`), which discards outstanding URBs on exit
> (`async_cancel` → `USBDEVFS_DISCARDURB`).

The §11 numbers and the "blocked on a VTX" conclusion came from `sdr/m7usb/s2_usb_bench`,
which **breaks out of its REAPURB loop on a URB error without discarding the still-outstanding
URBs**, leaving the device endpoint in a state where the next open reads `rc=-71/-75`
(wedge). Every streamraw/bench run capped at 2–64 KiB and wedged — a **tool teardown
artifact, not DFE under-production**. A full bringup (~45 s) was the only recovery,
which is why the sweep looked blocked.

`s2_usb3_ctl`'s async path does not wedge: 16 consecutive `bench-async` runs, 4
`streamraw … async` runs and 2 `demods8` runs all completed, `high_water` matched the
target depth every time, and `ping` kept answering PONG throughout.

### 12.1 Pure-USB depth matrix (`bench-async`, 8 MiB from `0x731d8000`, no DFE)

The tool's `print_rate()` divides by 2^20, so the printed "MB/s" is MiB/s (×1.049 → MB/s).
Every run: `mode=async`, `high_water == depth`, full `bytes=8388608/8388608`.

| chunk | depth 1 | depth 8 | depth 32 | depth 128 |
|---:|---:|---:|---:|---:|
| 8 KiB | 11.46 | 28.09 | 28.69 | 26.57 |
| 16 KiB | 10.78 | 26.93 | 28.20 | 27.81 |
| 32 KiB | 9.01 | 24.03 | 27.55 | 28.20 |
| 64 KiB | 9.63 | 24.59 | 24.37 | 27.28 |

**Depth is the lever, and it saturates.** depth 1 → 9–11.5 (the host round trip is the
serialiser); depth ≥ 8 → flat **~24–29 regardless of chunk**. That flat top is the
device's stock 2 KiB pool ceiling (§3.4 predicted "depth 128 stock pool flat at 31.1";
measured ~27–30, consistent within the MiB/MB and overhead margin). The §5 first
falsification row ("no gain at any depth") is **refuted**; the second row ("depth alone
is enough; the stock pool is the cap") is **confirmed**. Pool widening remains the next
lever (predicted 67–94 MB/s) but `can_widen=0` on this G3 build (§11 item 3).

### 12.2 host16raw route with the DFE (`streamraw … async`, bw=4, ant=0x01, 2 MiB)

| depth | rate | bytes |
|---:|---:|---|
| 1 | 16.47 MB/s | 2097152/2097152 |
| 8 | 20.91 MB/s | 2097152/2097152 |
| 32 | 23.83 MB/s | 2097152/2097152 |
| 128 | 16.39 MB/s | 2030144/2097152, `rc=-75` |

Depth helps the live route too (16.5 → 23.8, depth 1→32). The DFE path sits **below**
the pure-USB ceiling (16–24 vs 27–30 MB/s), so §11 item 2's "the producer limits the
host route" is **partly right** — but the magnitude was wrong: the DFE delivers full
2 MiB runs, not the 32 KiB bursts `s2_usb_bench` showed. depth 128 falls 67 008 B short
and wedges: 128 × 8 KiB = 1 MiB in flight exceeds the 480 KiB quiet ring, so the dump
engine overwrites unread slices (the hook's `avail > 3/4 ring` skip drops the overrun).
**The practical depth range is 8–32.**

**Strong-signal re-run (VTX re-locked, RXDFE rms ~16–19k vs ~1.5k on the noise runs):**
`streamraw … async` ant=0x04, bw=4, 2 MiB — depth 1/8/32 = **15.5 / 18.7 / 21.5 MB/s**,
i.e. the *same* band as the weak-signal runs above. The DFE producer rate is therefore
**not signal-limited**: a locked strong VTX does not lift it. The live route's ~21 MB/s
ceiling at depth 32 is the **M7 ring-read + `DEV_WRITE` path** (the hook reads the quiet
ring and ships it; that read loop runs below the 27–30 MB/s pure-USB ceiling even though
the USB pipe and the dump engine could feed more). This is the same M7-in-the-data-path
wall §18 describes for ap8, one layer up: depth-N removes the *USB* serialiser, but the
M7 ring read is the next wall, and it is ~25 % below what the bare pipe does. Lifting the
live route toward the pure-USB ceiling is an M7 read-path job (larger `DEV_WRITE` chunks /
fewer per-chunk stalls), not a USB or VTX job.

### 12.3 ap8 route (`demods8`, synchronous only)

| variant | rate | bytes |
|---|---:|---|
| uncached | 4.27 MB/s | 262144/262144 |
| `--dcache` | 4.44 MB/s | 262144/262144 |

ap8 is **M7-demod-bound, not USB-bound** (§18): `demods8` has no async/depth path
(`bulk_read_exact`), and the D-cache window adds only ~4%. §11 item 4's "14 808 B then
wedge" and "D-cache de-enumerates the AP" were **not reproduced** — both variants
complete the full 256 KiB and the hook and die survive. The route is a usable throughput
instrument on this build; its ~4.3–4.4 MB/s is the architectural ceiling and no depth
or pool change lifts it.

### 12.4 Net

- **The USB depth-N pipeline is verified on both routes.** host16raw reaches ~24 MB/s at
  depth 32; pure USB reaches the ~27–30 MB/s stock-pool ceiling at depth ≥ 8.
- **The wedge was the instrument, not the device.** Use `s2_usb3_ctl … async`
  (DISCARDURB on exit) for every multi-run sweep, not `s2_usb_bench` (breaks without
  discarding).
- **Remaining levers, in order:** (1) pool widening → predicted 67–94 MB/s, but
  `can_widen=0` on this build; (2) the DFE producer rate on the live route (16–24 MB/s
  vs the 61.44 rating) — needs a strong VTX lock to separate "DFE rate" from "noise
  I/Q"; (3) ap8 is closed at ~4.4 MB/s unless the M7 demod itself is reworked.

## 13. Pool widening measured: live route 16 → 44–59 MB/s; the bare pipe reaches 91–94; 61.44 still out of reach (2026-12-15)

> **Status:** ✅ bench observation on this unit/build (G3 `e3t_zv902 … 38460`, SN
> 753XM747026X2U). VTX **off** (noise) — the dump engine digitises at a fixed rate
> regardless of signal (§12.2's strong-signal re-run already showed the producer rate
> is not signal-limited), so the drain conclusions hold. Runs alternate between
> `dji_sdrs_agent` running and stopped; §13.4 shows the agent is not the cap. Every
> run through `s2_usb3_ctl … async`. `/data/local/tmp/odji` cleaned before each
> sweep (§13.5: a full `/data` silently truncates runs).

§12 left pool widening as the top remaining lever with `can_widen=0` on this build.
That zero is a **build property, not a firmware property**: `ODJI_USB_POOL_WIDEN=1
./build.sh` produces `s2_ap_hook_g3_pool.bin`, and swapping it over `s2_ap_hook_g3.bin`
(stock kept off-repo) makes `pool report` say `can_widen=1`; `pool widen 8192` and
`pool widen 16384` then both report `widened=1` with `node_size=16384`
(`ODJI_USB_POOL_NODE`). The report's `cfg0=2048/5` keeps showing the stock config
word — the widen action re-points the five element descriptors at non-cacheable
hook RAM in place, it does not rewrite the class config.

### 13.1 Drain matrix (bw=4, ant=0x08, `streamraw … async 65536 32` unless noted)

The tool's printed "MB/s" is MiB/s (§12.1). "full" = requested bytes delivered;
"early" = the run died mid-stream on a URB `-75` (§13.5).

| hook / pool | route | rate | bytes |
|---|---|---:|---|
| stock (2 KiB pool) | live | 16.21 | 64 MiB full (`cap_now_bw4.bin`) |
| stock | live | 16.44 | 32 MiB full |
| widen 8192 | live | 39.49 / 50.05 / 27.64 | full, full, full |
| widen 8192 | live | 33.54 | 7.1 MiB **partial, `rc=-6` = ENOSPC** (§13.5) |
| widen 16384 | live | 50.71 / 44.09 / 41.22 | full, full, full (41.22 at depth 64) |
| widen 16384 | live | 51.46 / 52.12 / 50.67 | full, full, early |
| widen 16384 | live | 58.66 | 4 MiB early |
| widen 16384, agent stopped | live | 43.90 / 52.20 | full, full |
| widen 16384 | live, 1 MiB device slices | 51.62 | 16 MiB early |
| widen 16384 | **pure USB** (`bench-async`) | **91.43 / 93.77** | 8 MiB full |

Widening the pool moves the live route from ~16 to a **44–59 MB/s band** (best single
run 58.66; high variance, occasional early death). The §12.1 prediction "67–94 MB/s"
is **confirmed on the bare pipe** (91–94) but **not on the live route**: the live
route lands ~20 % below the bare pipe even with the same widened pool, so §12.2's
"M7 ring-read + `DEV_WRITE` wall" is the binding constraint, and widening moved it
from ~24 to ~55 rather than removing it.

### 13.2 Where the ~55 cap lives: instrumented stream loop

The hook's `run_iq_stream_raw` now appends four stats words after the data
(`[total ticks, ticks spent in the avail<need wait, slices sent, ring skips]`;
tick ≈ 1 ms) and `s2_usb3_ctl` reads `expected+16` so the tail lands in the capture
file. Full runs read:

| device slice | agent | total | wait | slices | skips | rate |
|---:|---|---:|---:|---:|---:|---:|
| 16 KiB | stopped | 722 | **2** | 2057 | 57 | 43.90 |
| 64 KiB | stopped | 300 | **1** | 259 | 25 | 52.20 |

**The hook never starves.** 1–2 wait ticks out of 300–722: the DFE ring always held
more than one slice when the loop looked, so the DFE producer is not the cap on the
live route either. `skips > 0` on every full run confirms the hook runs *below* the
DFE's 61.44: the ring overruns and the `avail > 3/4 ring` skip drops the overrun.
The cap is inside the send loop itself (per-`DEV_WRITE` pacing against the ring and
the gadget's completion behaviour), not in ring supply, not in slice size, not in the
stock agent.

Slice-size sweep at constant pool: 16 KiB / 64 KiB / 1 MiB device slices all land in
the same 44–59 band (51.46 / 51.62 vs 52.20 / 50.71). The earlier "1 MiB slices are
too big for the 1.5 MiB ring" reading was an **ENOSPC artifact** (the 15.01 MB/s run
truncated at 24 MiB of a full `/data`); re-run clean it is 51.62, i.e. no slice-size
penalty. A bigger ring (≥4 MiB so 1 MiB blocks fit without the skip reset) is
therefore **not** a rate lever on this build, only a skip-rate lever.

### 13.3 Agent contention re-checked

§11 item 1 suspected `dji_sdrs_agent` contention. With the widen hook and the agent
`pkill`ed, full runs still land 43.90 / 52.20 with wait≈0 — the same band as agent-on
runs. **Not observed on this build:** agent contention as the cap. (The agent is
still needed for bringup; stopping it only affects post-bringup runs.)

### 13.4 Bench pitfalls observed on this build

- **`/data` full truncates runs silently.** At 98 % used, `streamraw` dies mid-write
  with `rc=-6` (the tool's `async_write` sees `sys_write ≤ 0`) after 7–24 MiB. Two
  separate sweeps were contaminated this way before it was caught. Clean
  `/data/local/tmp/odji/*.bin` before every sweep and check `df`.
- **The die degrades after each `streamraw`.** The next bulk IN returns `-71`
  (`ping`, `r32`, and even the next stream's bulk IN) within ~1 s and does not
  recover in 15 s; control OUT still works. A full bringup is the only recovery, so
  every bench number above is one-valid-run-per-bringup. The earlier "`-71` at depth
  64" was this, not a depth limit: depth 64 on a fresh die completes (41.22).
- **`-75` is ambiguous.** It is the terminating URB status: on full runs it is the
  normal end code; on early runs the stream died at the same code with bytes short.
  Distinguish by `bytes` vs requested, not by the rc.
- **bw=3 `streamraw` is still broken** (`rc=-108`, ~0 bytes) on both the stock and
  the widen hook — the bw=3 ring/subframe geometry, independent of the pool. Unchanged
  by this work.
- **The stats tail is lost on early deaths** (the loop breaks before appending it),
  so stats only exist on full runs.

### 13.5 Net and remaining levers

- **bw=4 host16 continuity (61.44 MB/s) is not reached.** Best observed 58.66,
  typical 44–59, high variance, occasional URB `-75` early death. Gapped bw=4
  captures remain the working mode; `cap_widen_bw4.bin` (27.64 MB/s run) decodes to
  57 hsync vs 7 for the stock-hook capture — line integrity improves with drain, but
  the capture is still gapped (skips > 0).
- **Levers, in order:** (1) fix the bw=3 `streamraw` ring geometry → 30.72 MB/s
  payload fits under even the worst widen-hook run → gap-free capture today
  `[estimate]`; (2) pool element **count** 5 → 8 (128 KiB of device-side buffering)
  — may kill the early deaths but is not expected to lift the ~55 cap
  `[estimate]`; (3) accept gapped bw=4 and mask skips with decoder coast/holdover
  (the visor-free port of that policy is already on the list); (4) bypass the
  CherryUSB bulk class for the stream (queue TRBs directly) — the only route that
  attacks the ~55 send-loop wall itself, and the largest rebuild.
- **Falsification rows:** §12.1 "pool widening → 67–94" — confirmed bare-pipe,
  refuted live-route (44–59); §11 item 1 "agent contention caps the live route" —
  not reproduced with the widen hook; §12.2 "the M7 ring-read + `DEV_WRITE` wall is
  the next wall" — confirmed, now measured at ~55 with the widened pool.
