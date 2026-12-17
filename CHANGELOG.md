# Changelog

## Unreleased (Live Analog VTX Decode, Goggles 2/3 SDR Parity & Public Cleanup)

- **Sparrow2 DSP documentation.** The [CEVA-X reference](findings/dsp/README.md)
  separates the N3 image checks, G3 and G2 comparisons and external SDK results.
- **Analog field timing and recovery.** AP8 shared memory publishes once
  per accepted field. The viewer records field IDs and repush results.
  Separate counters track decoded, interpolated, held and blanked rows.
  The [N3 bench](findings/sdr/n3-bench.md) includes opt-in NEON and
  parallel replay, PAL/NTSC gap tests and synthetic antenna comparisons.
  Older device replay missed deadlines despite a 59.943 fields/s average.
  The G3 transport experiments are documented separately.
- **Retune fence for sticky analog video.** A channel change (`set-mode analog`
  frequency, `center` fine-tune) while a video frame is retained no longer
  flashes the spectrum/meters canvas: the last picture stays on screen with a
  `RETUNING` HUD (target frequency + elapsed time, repainted every 250 ms)
  until the new channel locks, then video resumes on the first new field.  If
  the new channel does not lock within the fence timeout, the fence expires,
  sticky video drops and one meters repaint clears the frozen frame.  Search,
  digital switch and route/standard/bandwidth/window changes still reset to the
  meters canvas.  The timeout is `set-fence <ms>` in `analog.cmd` (default
  `4000`, clamp `60000`, `0` restores the previous flash-to-meters behaviour);
  live state is published as `fence=` / `fence_ms=` in `analog.status`.  The
  decision helpers (`odji_fence_arm/_step/_hud_due`) are pure and live in
  `video_state.h`; `test_video_state.c` covers arm/resolve/expire and HUD
  pacing (`video_state host test: ALL PASS`).  The daemon cross-compiles clean
  (`-Wall -Wextra`, aarch64 E3T target).

- **Analog `host16` no-skip intake: field phase now carries across capture gaps.**
  The daemon estimates the inter-window gap from the wall-clock interval between
  two consecutive captures minus the previous window's own length, passes it via
  `fm_cvbs_set_gap()` and feeds `fm_cvbs_push_i16()` on a monotonic sequence,
  instead of resetting the line state with `fm_cvbs_reset_line()` before every
  window. `fm_cvbs_gap()` advances `cur_line`/`field_parity` by the true elapsed
  time, so lines decoded after the gap land on their real rows instead of being
  placed backwards from the next V-sync; before lock, after a
  tune/antenna/standard/route change, or on a non-positive estimate it falls back
  to the reset path by itself. Live-verified on Goggles 3 (fw `01.00.1600`,
  NTSC VTX `5658 MHz`): the operator judged the picture clearly better than the
  reset-per-window baseline (less rolling, fewer re-lock artifacts); the
  field-completion rate stays gated by the windowed feed (~4.5 fields/s at
  ~11.5 windows/s), so the gain is row placement, not rate. Details:
  [`findings/sdr/analog-intake-chroma-snr.md`](findings/sdr/analog-intake-chroma-snr.md)
  §17.1.

- **`tools/duml`: discovery no longer assumes `lsusb` or a fixed product id.**
  `exp_blackbox_rce.py` gated every run on `lsusb -d 2ca3:0020`, which does not
  exist on Windows, so the tool reported "no DJI DUML device on USB bus" on a
  device the browser could see. Discovery now enumerates through pyusb (the
  same path that later opens the pipe) and prints every DJI device it can see
  when nothing matches, with the WinUSB/Zadig hint. `UsbTransport.find()` also
  selects on the MI4 interface (`0x04`/`0x85`) instead of `idProduct 0x0020`,
  because the goggles change PID with the USB mode — the G2 was observed as
  `2ca3:0021` in video mode. A failed `find()` is now a one-line error instead
  of a traceback. Tests: `tests/test_probe_usb.py` (5 cases, injected fake
  `usb.core`, no hardware).

- **Goggles 2 (`ZV900` / Pigeon) fullscreen `GRAP0` display fix + RTA7 `sh=8` / `--7m68` / `--lock-all-tables`.**
  Added mutex-serialized `odji_display_hook_repush_with_pre` and
  `odji_display_hook_set_hold_ui` in `display_hook.c` plus opt-in `g2-fullscreen`
  3x `pre_push` scaling in `sdr_view.c` (eliminates alternating stock-UI flash on
  Goggles 2; verified live with `setsid` launch). Upgraded `pigeon_rta7_hook.c`
  with shift tier `8`, `mb[11]=pk`/`mb[12]=zw` diagnostics, and `CMD_STREAM_7M68`
  (`--7m68` in `pigeon_sdr_daemon.c`/`pigeon_iq_tx.c`), and added opt-in
  `--lock-all-tables` (`0x0E8DDC..0x0E8DF4` 5.8 GHz search table) to
  `tools/pigeon/pigeon_patch_analog.py` and `sdr/g2_analog_start.sh`.

- **Goggles 2 (`ZV900` / Pigeon) internal 5.8 GHz analog RX + Route C `VIDEO0` pipeline.**
  Added [`tools/pigeon/`](tools/pigeon/README.md) (`pigeon_unpack.py`,
  `pigeon_repack.py`, `pigeon_patch_analog.py`), Pigeon volatile bringup &
  streaming stack (`sdr/pigeon_bringup.py`, `sdr/pigeon_adb.c`,
  `sdr/pigeon_rta7_hook.c` with 4-tier `ubfx` auto-shift + `DACR`/`VBAR`-safe
  `CMD_SET_NF`, `sdr/pigeon_iq_tx.c` 16 KiB `clz`-LUT `FM_S8` + 92 KB batching,
  `sdr/pigeon_sdr_daemon.c` 16-URB async `bulk10` + `analog.status`/`analog.cmd`,
  `sdr/g2_analog_start.sh`, plus `pigeon_dmi_cmd.c`/`pigeon_peek.c`/`pigeon_ddr_scan.c`),
  and Route C direct `VIDEO0` renderer [`mods/mods/g2-video0/`](mods/mods/g2-video0/README.md)
  (with `odji_display_hook_get_handle`/`odji_display_hook_push_direct` in
  `display_hook.c`). Live-verified on `e3t_zv900` (`10.00.81.84`) with R5 VTX,
  `VIDEO0` (`plane_id=4`), and full stock `--restore`. See
  [`docs/g2-analog.md`](docs/g2-analog.md) and
  [`findings/sdr/pigeon-zv900-architecture.md`](findings/sdr/pigeon-zv900-architecture.md).

- **The quiet window is confirmed on the N3: 0 changed bytes at `0x73340000`.**
  With the `za530_lite` AP hook loaded, `quiet_window_probe.py` sampled 30 times at
  100 ms: the 512 KiB window and the old-ring negative control never changed, while
  stock's `HARQRAM0` changed **9,918,554 bytes across 29 pairs**. The ring move and the
  future D-cache window are safe. The positive control also shows the default 16 ms
  `CMD_IQ_CAPTURE` path, still in `HARQRAM0`, is exposed to those writes — the next
  thing to measure. See [`findings/sdr/m7-dcache.md`](findings/sdr/m7-dcache.md) §2.3.

- **Recovery kit live-verified on N3 (`safe_restore.py` v2.0).** The shipped tool
  could not actually run against the unit: toybox `dd` rejects `bs=4M` and has
  `conv=` disabled, `adb exec-in` does not exist, and `adb exec-out` merges
  stderr into stdout. v2.0 uses numeric `bs=1048576`, double-read confirmation,
  streaming hashes (no multi-GiB RAM), `2>/dev/null` on reads, stdin writes via
  `adb shell dd ... && sync` (no `/data` staging), `force_ro` handling for
  `boot0`/`boot1`, a 180 s stall watchdog, and `--all` / `--complete` /
  `--snapshot-live` / `rehearse`. A full 26-target kit (24 GPT partitions +
  `boot0`/`boot1`, 7.3 GiB) was taken and `verify --complete --live` matched
  22/22 non-snapshot partitions; the live write path was proven with `rehearse`
  on `panic` and an inactive-slot `vendor` restore. The kit also exposed a real
  drift: `dji_sdrs_agent` remounts `/vendor` rw at boot to switch the Sparrow2
  multi-type firmware and copy NVRAM into `/cali`; a write-quiescence guard now
  waits for the block counters to settle before a snapshot. Under enforcing
  SELinux `su:s0` cannot open block devices, so restores use the
  `dji_services` `19/31` RCE (`--auto` / `--via-services`) with unique chunked
  staging and a completion marker; verified on inactive `vendor` (144 MiB) and
  `system` (624 MiB). See
  [`tools/safe-restore/README.md`](tools/safe-restore/README.md) and
  [`findings/root-and-security/rescue-matrix.md`](findings/root-and-security/rescue-matrix.md).

- **clip-poll measured on the N3: 62 % → 20 % of one core.** With ten clips and the
  mod preloaded from `/vendor`, `dji_media_server` falls from 1,491 ticks/24 s
  (`mode=0`, query passing through) to 513 ticks/26 s (`mode=1`, answer cached).
  That is ~42 percentage points of one core (~10.5 % of all four), and
  `clip-poll.state` shows one real query per ~8 s (the 10 s age cap) with ~1 hit/s.
  The A/B ran in the `dji_services` domain via the stock `sys_perf` hook, because
  the adb `su` domain cannot read `/proc`; the method notes are in
  [`findings/firmware/analog-cpu-re.md`](findings/firmware/analog-cpu-re.md) §7/§8.1.

- **Pigeon: the `0x0904` DUSS route does not exist on N3 0900.**
  `duss_shell msg_send host_id=0x904 cmd_set=0x0 cmd_id=0xb data=0002` from
  `dji_services` returns `-1007 Fail for no enough resource`, and no service's
  `mb_route_table` in `dji.json` has `vt_air:4` (`94`/`904`): `camera_service` has
  `92`/`96`, `system_service` and `gls_sdr` have `90/91/95/97`. The shutdown frame
  cannot be delivered through a compiled route; the WLM `0x51/0x1D` frame remains
  the candidate. Method and log in
  [`findings/sdr/radio-control-and-telemetry.md`](findings/sdr/radio-control-and-telemetry.md) §5.9.

- **Pigeon shutdown: the `0x0049xx` word decoded, and the stock path corrected.**
  [`findings/sdr/radio-control-and-telemetry.md`](findings/sdr/radio-control-and-telemetry.md)
  §5.5–§5.8 now answer the last two open questions from the agent's own code.
  The "class word" is not one field: the 32-bit constant at message `+0x06` is
  `dst_host` (`0x0900` profile, `0x0904` reboot, `0x0907` route switch) plus
  `attrib = 0x0040`, proven by the `mov w8,#0xb` / `mov w9,#0x904` /
  `movk w9,#0x40,lsl#16` / `stur w9,[x8,#0xff]` sequence in
  `sa_relay_shutdown_pigeon` (`0x2d1ac`)
  and by `duss_event_send_sync_v2`'s own `to machine/host` log format. Host type
  9 is `vt_air` in `libduml_frwk`'s 32-entry name table (`duss_parse_host_id`),
  so `0x0904` is `vt_air:4`; `dji_sys`'s `sys_platform_e1e_wm260_reset`
  (`0xe19c0`) sends the identical `0x00/0x0B` frame to peer `0x0904` after
  printing "Send power off cmd to sdrs_agent for rebooting p1". The relay handle
  is the agent's DUSS event client (`sa_info+0x20`, route table
  `sdrs_agent_service/sdrs_agent`, host `0x0e04`), not a CDC/ttyACM channel.
  **Correction:** the relay path never runs on stock — `sa_relay_init` is gated
  on `-r` and on a `relay` config object that `dji.json` does not have, the boot
  kmsg shows the non-relay branch (`brload`), and no blackbox log line mentions
  "relay". What does run is WLM's `0x51/0x1D` (54 B, power level at data[4]) to
  `0x0e04`; with no `reboot_host` configured, level 2 only holds reset and cuts
  GPIO 96/99. Also documented: the exact `duss_shell` grammar
  (`duss_shell msg_send host_id=0x904 cmd_set=0x0 cmd_id=0xb data=0002`), that
  the shell is itself a `0x00/0x89` command, and the two-step test that
  separates "route resolves" from "RF actually drops".
- **The device-side USB cap is one 2 KiB class element per DMA (`CMD_USB_POOL`).**
  Host depth is solved (PR #49/#50) and saturates at ~30–32 MB/s. That ceiling is
  the stock CherryUSB `f_bulk` pool: in the live N3 `01.00.0900` image
  `usbd_bulk_init` stores `(0x800, 5)` twice at `0xa458..0xa462` and
  `usbd_bulk_write` (`0xab80`) loops `n = min(elem->cap, remaining); memcpy;
  queue`, so a 64 KiB `DEV_WRITE` is **32 submissions on EP `0x8b`**, each with
  its own completion, ZLP and task wakeup. 2048 B / 32.6 MB/s = **62.8 µs per
  element**, against the third-party `47 µs + 9.2 ns/B` fit's 65.8 µs (31.1
  MB/s) for the same stock pool — the same mechanism on two units. That also
  excludes our own chunking (the matrix is flat 8→64 KiB at depth ≥ 8), the
  512-byte max packet (4 packets ≈ 5 µs of a 63 µs element) and the host
  handshake (depth 8→32 does not move). `sdr/s2_ap_hook.c` gains
  `CMD_USB_POOL` (id 19): a **read-only report** of the class, both `(size,
  count)` configs, the ring mask and all five `{elem, buf, cap}` triples in
  every build, plus a **widen/revert** action that exists only in an
  `ODJI_USB_POOL_WIDEN=1` build, needs a magic word, refuses unless the class
  still matches the stock shape, requires all five elements parked (idle), and
  range-checks every pointer before dereferencing it. Five 16 KiB replacement
  buffers live in `.bss` (184,512 B, inside the 256 KiB `HOOK_RAM`).
  `s2_usb3_ctl pool [report|widen [size]|revert]` drives it; `size` is
  512-aligned up to the built slot (16 KiB by default, so 8 and 16 KiB are both
  real experiments; 32 KiB needs a rebuild *and* a bigger `.bss`). The widen
  records the class/pool/array/element identity and `revert` revalidates it, so
  a torn-down class drops the record instead of writing stale pointers.
  Predicted 8/16 KiB → 67/83 MB/s (third-party fit, not measured). Addresses, mechanism, bench plan and the
  falsification table are in [`findings/sdr/usbdev-bulk-pool.md`](findings/sdr/usbdev-bulk-pool.md);
  no hardware run yet.
- **`mod_clip_poll`: the analog CPU spent on O4's background-clip question, removed
  (N3 fw 0900).** While O4's background recorder is idle, `RecordManager::bgRecTask`
  in `dji_glasses` asks the media service for the last background clip every second.
  The service caches nothing: `MediaBackgroundRecorderObj::getPlayBackUrl()` opens
  every `.mov` in `/mnt/media_rw/emulated` and runs `avformat_find_stream_info` on
  each to read its length, so the cost is one ffmpeg probe per clip per second. In
  analog that recorder never starts and the loop runs for the whole flight at UI
  priority. The new mod interposes `media_recorder_get_param` (exported by
  `libMediaRecorderClient.so`, called through `libapp_util.so`'s PLT) and answers
  only mask `0x10` / recorder id `1` from the first successful reply while
  `analog.conf` says `mode=1`; every other query — including DJI's own frame-rate and
  record-state calls — forwards through `dlsym(RTLD_NEXT, ...)`. The kept answer is
  dropped after a 10 s pause in the asking, on another recorder handle, on a failed
  call, outside analog, and after 10 s of age (our addition: with only the pause rule,
  1 Hz polling refreshes the timer forever and a new O4 clip would never be seen).
  Only the 8-byte head and the 256-byte path at `+0x54` are written back. Opt-in,
  `LD_PRELOAD` (a dlopen-only copy is not in the PLT's lookup order); host test covers
  hit, pause, freshness, pass-through, handle change, failure, analog off and the
  `analog.conf` parser. Firmware evidence (addresses, mask literal, the ffmpeg call
  chain), the upstream G3 numbers (9.3 % → 2.7 % of four cores, **theirs, not ours**),
  the A/B measurement plan and the interaction with `setprop dji.media_server 0` are
  in [`findings/firmware/analog-cpu-re.md`](findings/firmware/analog-cpu-re.md) §5/§7/§8.1.

- **Depth-N host USB reads (`sdr/usb_bulk.c`).** The host used one blocking
  `USBDEVFS_BULK` per 64 KiB (25.5 MB/s, 2.45 ms per transfer). A new freestanding
  ordered pipeline posts K bulk-IN URBs of S bytes (`bench-async`, default
  8 KiB × 8; up to 64 KiB × 128), reaps with the non-blocking form of
  `USBDEVFS_REAPURB`, refills before consuming, and reassembles strictly by
  submission sequence. A short URB is topped up, a failed URB stops at the gap,
  and a refused submit falls back to synchronous reads. 98 host checks cover
  FIFO/LIFO/random completions, shorts, failure, refill and fallback. The old
  `streamraw ... async` path wrote completions in reap order; it now uses the
  same ordered pipeline. `bash sdr/build.sh` and CI run the new test. The
  chunk × depth matrix and the pool-dependent 31/67/94 MB/s prediction are in
  [`findings/sdr/urb-pool.md`](findings/sdr/urb-pool.md); no hardware run yet.
- **Ring moved out of stock's I/Q pool; M7 D-cache window ported, default off, with a runnable quiet-window probe.** Our streaming ring sat at `0x731d8000`, 1.875 MiB, which runs through stock's `SHARERAM`, all of `HARQRAM0` and the bottom of `HARQRAM1`; L1C keeps two live 4 × 122,880 B I/Q blocks in `HARQRAM0`, so stock's own DMA could overwrite the middle of every capture. `sdr/s2_ap_hook.c` now derives one base and one ring length for every streaming consumer from a placement block (`ODJI_RING_QUIET`, **default on**; `-DODJI_RING_QUIET=0` restores the old base and lengths, and with it the N3 image is byte-identical to `841563d`, `dd55b18…`). The only quiet 512 KiB is `0x73340000..0x733bffff`: one RXDFE subframe is 122,880 B (15,360 sample pairs × 8 B), `bw=4` two lanes delivers 122,880 B/ms, so 4 subframes = 491,520 B = **4.000 ms** (2.000 ms at `bw=5`), and 524,288 − 491,520 = 32,768 B is the packer's frame buffer — a 5th subframe (614,400 B) does not fit, which is why the ring stops at four. The earlier memo's "4 subframes = 2 ms at `bw=4`" applied the `bw=5` rate to `bw=4` and is corrected. The 16 ms `CMD_IQ_CAPTURE` snapshot (the default analog route) cannot move — no 1.9 MiB window is quiet — so it stays at `0x731d8000` and is the remaining exposure. On G3 `ODJI_RING_QUIET` is forced to 0: every G3 M7 image is PRAK/TBIE-encrypted, so the window is unverified there and the G3 images are unchanged. [`findings/sdr/m7-dcache.md`](findings/sdr/m7-dcache.md) re-implements the Tinkerglass cache technique clean-room: `sdr/m7_cache.h` maps the same window as write-back cacheable Normal memory in MPU `R13`, invalidates before enabling `CCR.DC`, maintains by set/way (`CCISW`/`CCSIDR`), and cleans + disables + drops the region on exit. `run_iq_demod_s8` uses it only with `-DODJI_M7_DCACHE=1` **and** `a3` bit 25 (new `s2_usb3_ctl demods8 … --dcache`). Three interlocks refuse the switch instead of trusting it: the window must be one exactly-covered MPU region (a compile-time check ties ring + frame buffer to it), no other enabled region may be Normal-cacheable **and overlap** the window (`M7C_ERR_OVERLAP`), and no region anywhere may be cacheable (`M7C_ERR_STOCK_CACHEABLE`; `CCR.DC` is core-wide). `sdr/test_m7_cache.c` models an 8 KiB 4-way cache with a 16-region MPU: ten checks including the window's exact first and last byte (`0x73340000` / `0x733bffff`), the bytes either side, the ring arithmetic, and both interlocks; deliberate mutations each break it, and it is a model, not hardware evidence. New `sdr/quiet_window_probe.py` is the bench step that settles the assumption without the cache: it samples the window, stock's `HARQRAM0` as a positive control and the old ring bottom as a negative control through `CMD_READ_MEM`, and reports CONFIRMED / REFUTED / INCONCLUSIVE; its verdict logic is covered by a `--selftest` that `build.sh` and CI run. Expected gain 2.7–4× on `ap8` (`[inference]`); bench plan and corruption detectors in the memo.

- **Analog ecosystem survey and `gate_stats.py`.** [`findings/mods-and-ui/analog-ecosystem-and-borrowables.md`](findings/mods-and-ui/analog-ecosystem-and-borrowables.md) reads tinkerglass PR #84 (AGPL, ideas only), `tinkerglass-upstream`, AnalG3N (MIT fork) and the MacieGx fork docs, states the licence boundary, and ranks what to re-implement clean-room: a mod contract with cross-processor `build.images`, safety invariants + a recovery ladder, a single device contract, a compatibility matrix, a latency budget; and panel pacing, per-ms antenna pick, torn-line replacement, QUALITY/FAST modes, 10/20 MHz, H.264 recording and the USB transfer-size repoint. [`tools/gate_stats.py`](tools/gate_stats.py) turns a `gate-scan.txt` into period, strong-phase duty, chain lockstep and stall counts, with an offline `--selftest` (a synthetic `500 ms` cycle) now run in CI.

- **Clipping-aware antenna diversity (off by default).** A +30 dB overload that clips one RXDFE lane damages rows while the H-sync counter stays put, and normalising a clipped vector cannot recover its angle. `sdr/rx_diversity.c` adds an integer-only, freestanding, libgcc-free selector: per 256-sample block it counts samples at the rail (default 2040 for the 12-bit samples the dump engine delivers in int16), rejects a silent lane, requires a 4× clip advantage before moving, and uses two-block hysteresis. `set-diversity 0|1` / `--diversity 0|1` wires it into `host16`/`host16raw` with `mimo*`/`div*` only; `host8`/`ap8`/`raw` carry one lane and `combine*` keeps its sum. Disabled, the decode path is byte-identical. Host suites: `test_rx_diversity.c` (clean, one/both clipped, silent, threshold, hysteresis, odd counts, phase continuity) and `test_fm_cvbs --diversity`, which reruns the transient scenario through the real selector: at 2 ms the damaged rows go 31→0 NTSC and 31→0 PAL, PSNR back to the clean 25.08/24.83 dB, at the cost of ~1 block of residual clipping. The I/Q and overload are synthetic; the bench plan (rail verification, real lane delay/SNR, CPU) is in [`findings/sdr/clip-diversity.md`](findings/sdr/clip-diversity.md).
- **FM-CVBS decoder: capture-gap line placement, relative colour killer, interlace relock, VBI blanking, PAL colour, dropout repair.** A capture window starts mid-field, so lines decoded before its first V-sync have no known row; `fm_cvbs_reset_line()` stages them (352-line ring) and `place_staged()` addresses them backwards from that V-sync, discarding an overflow instead of guessing. The colour killer now compares burst power against the noise measured in the same burst window (`K · 4 · noise / n`) with hysteresis and a bounded chroma gain (`1.0–8.0`), and drops colour lock on H-sync loss. A V-sync that lands in the half-line band re-phases the next H-sync once, keeping 262.5-line interlace aligned; a vertical-interval half-line is drawn black. PAL rotates the swinging burst back to the unswung axis per line and un-inverts V. Short dropouts (≤ 4 rows) are rebuilt from their neighbours at field end; longer holes keep the previous field. Host suite grew to 16 tests (`ALL PASS`): `4 ms` gap `23.21 dB` vs `9.57 dB` unplaced, `35 %` chroma band `24.77 dB`, interlaced `25.02 dB`, PAL 625i `24.04 dB`, windowed+reset `24.93 dB` vs `25.01 dB` whole, dropout repair blend `170,85`/`85,170`. The standard can also be forced by hand: `set-standard 0/1/2` (`--std auto|ntsc|pal`) sets `force_std`, rebuilds the line geometry and chroma LO table immediately, and `auto` resumes detection at the next V-sync. Forced PAL decodes `23.86 dB`, forced NTSC `25.02 dB`; the analog-menu STANDARD row already sends the command. The daemon calls `fm_cvbs_reset_line()` once per capture window. See [`findings/sdr/analog-fm-cvbs-and-ui.md`](findings/sdr/analog-fm-cvbs-and-ui.md).
- **Receive-cycle measurement and capture-stall watchdog in the daemon — cycle reproduced live on G3.** `gate-scan [n]` samples the four RXDFE `+0x18` registers, the active chain's `+0x1c` and the `0x5002005c` DMA pointer once per capture window into `gate-scan.txt`. On our Goggles 3 (`e3t_zv902`, fw `01.00.1400`, build `32055`) the median cycle period is `511 ms` at `5785 MHz` and `519 ms` at `5866 MHz`, with `~0.33` strong-phase duty and all four chains in lockstep on `298/300` samples; no DMA stall in `32 s`. While capturing, the daemon reads the DMA pointer every ~`0.5 s`; three zero reads trigger one `RESTORE_DIGITAL` + re-tune, and an unrecovered stall publishes `stall=1` / `dma_ptr=0` in `analog.status` and writes `stall.flag`.
- **DVR/gallery screen-change hardening in the UI mods.** `mod_sdr_view` used to cache the 1920x1080 dmabuf set once and never re-scan while any surface was present; the DVR player and gallery map and unmap their own 1080p buffers, so the overlay could keep blitting through a pointer that had already been unmapped. It now re-scans `/proc/self/maps` every `2 s` and skips the tick where the set changed. `mod_display_hook` also refuses `odji_display_hook_repush()` when the last pushed buffer's page is no longer mapped (`mincore()`), instead of asking the display engine to re-present a freed frame. Host tests cover the surface-set comparison and the unmapped repush; a live DVR/gallery cycle on hardware is still pending.
- **Radio-side analog limits recorded as an external report.** [`findings/sdr/analog-receive-cycle.md`](findings/sdr/analog-receive-cycle.md) records a third-party `507 ms` receive cycle (dead/weak/strong third), the `0x5002005c` DMA-pointer capture stall, the `0x71216180` gain table and the dead-phase antenna behaviour. Single unit, fw `01.00.1600`, not reproduced here. [`findings/mods-and-ui/ecosystem-comparison.md`](findings/mods-and-ui/ecosystem-comparison.md) gains an analog-receiver fork table; no third-party code is included.
- **Application layer complete (heatmap, compass, motion, black box):** added `apps/ant-compass` (coarse AoA from two-chain phase, configurable baseline and `--invert`), `apps/rf-motion` (passive motion score from signal/H-sync/scan changes), `apps/blackbox-viewer` (host-side ring of raw I/Q snapshots) and shared `apps/odji_app_common.py` (adb transport, status/survey parsing, raw I/Q lane/pair statistics). All four apps are stdlib-only, read the `odji-sensor-v1` files, and ship 37 host tests. Live G3 checks on B8: compass `phase=-62.7°`, `bearing=-20.2°`, `coherence=0.725`; black-box snapshot `rms0=1571`, `rms1=699`; heatmap 4 chains + 6 pairs. The B8 VTX matrix is **115/115** (`findings/sdr/analog-matrix-g3-b8-full.csv`), with `host8` decoding 23/23 cells and `ap8` 23/17.
- **Sticky analog video — no more meter/video flashing:** once the FM-CVBS demod produces a field, `s2_sdr_daemon` keeps publishing the analog video canvas (last frame, `HOLD` in the HUD during a transient unlock) instead of falling back to the spectrum/meters canvas. Channel/search/digital changes reset the state, so a new tune scans until it locks again. The decision is isolated in `sdr/video_state.h` and covered by `sdr/test_video_state.c` (`video_state host test: ALL PASS`); the analog loop sleep drops from 30 ms to 5 ms while video is held. `mod_sdr_view` bumps to `0.2.0` and documents the sticky behaviour.
- **AP8 phase windows 256 KB → 1.5 MB:** small `CMD_IQ_DEMOD_S8` windows left ~150 ms of
  dead time per 8 ms of RF, so the demod lost flywheel lock and the canvas flapped between
  video and the scope view. The daemon now requests 1.5 MB contiguous phase windows (~102 ms
  of RF, inside the AP ring's ~122 ms buffer), so the stateful demod sees near-continuous
  signal. Live-verified on G3 with a B8 VTX at 3 m via ANT3: hsync pinned at 100 across reads.
- **`tools/keep_awake.sh`:** holds the typec `otg_state` so the `dji_sys` idle path cannot
  suspend USB/ADB during a field session; restores the captured state within the poll
  interval and never publishes to the `gui_user_status` bus.

- **Application layer + first app:** added the versioned [`docs/odji-sensor-api.md`](docs/odji-sensor-api.md) contract (`analog.status`, `analog.cmd`, `ant-survey.csv`, draft `ant-stream`/`ant-aoa`/`blackbox`/`motion`) and [`apps/ant-heatmap/`](apps/ant-heatmap/), a stdlib-only terminal heatmap for every RXDFE chain and two-chain pair on N3/G3. It reads the daemon files only (no USB/hook access), supports live adb, saved files, JSON and a watch mode, and ships 14 host tests. Verified live on N3: `ANT3` RMS `648`, pair `0x0c` `629/638`, correlation `+439`; device restored to stock afterwards.
- **Complete antenna path/combination map:** `analog_routes.c/.h` now enumerates all 23 capturable modes — AUTO, the four single chains (`ant2`/`ant3`/`rx0`/`rx1`) and all six two-chain pairs (`01`/`02`/`03`/`12`/`13`/`23`) each as `MIMO`/`DIV`/`COMBINE` — plus raw mask specs (`0xNN`, `mask:`, `div:`, `combine:`). The daemon selects DIV/COMBINE by role for every pair, `capture` honours the selected mask, and a new `ant-survey`/`s2_usb3_ctl antsurvey` probes every chain and pair with per-lane RMS, correlation and sign. Statistics use the last quarter of the capture and retry short captures three times to survive the RF duty cycle and stale single-lane data. Host test: `analog_routes host test: ALL PASS (23 modes, 6 G3 pairs)`. Live N3: `30/30` route x antenna cells across all five routes (including AP8) and `23/23` full-mode cells `match=yes`. Live G3 (`e3t_zv902` fw `1400`): `115/115` cells across all five routes and all 23 modes (`92/92` stable routes + `23/23` AP8), plus a live 4-chain/6-pair survey at `5785 MHz`. The G3 run also fixed `analog.cmd` startup replay (read to EOF), added a warm-up/discard pass to the antenna survey, and uses a smaller `0x000f0000` G3 snapshot to avoid lapping the DMA ring; `analog_matrix.sh` now waits for transient G3 USB re-enumeration. Raw lane mapping, surveys and the complete map are in `findings/sdr/antenna-paths-and-combos.md`.
- **Multi-route analog RX with antenna diversity and combine:** `analog_routes.c/.h` select route and antenna per band, scan candidates and match them against the measured signal; the daemon uses the same table for its 5.8 GHz analog path. `fm_s8_ap.h` adds the FM-S8 phase LUT (max error 1.07 codes). Host tests: `analog_routes` and `FM-S8 AP` both pass; `analog_matrix.sh` measures the route/antenna matrix on hardware and writes the CSVs under `findings/sdr/`.
- **`odji-mods` control plane:** `mods/host/odji_ctl.py` and `odji_tui.py` drive a 21-mod manifest (`mods/manifest.toml`) with risk level, device applicability, dependencies and host helpers; commands cover list/status/doctor/enable/disable/install/uninstall/start/stop/apply/logs/adapters plus persistence install. 19 offline tests run against a fake adb device.
- **Firmware census:** `findings/sdr/sparrow2-firmware-map.md` (core image census, memory map, per-core module inventory, L1C band table, TXDFE register interface, `pwr.bin` decoding, IPC queues) and `findings/sdr/sparrow2-g3-live-surface-scan.md` (live G3 census: on-unit images vs offline corpus, `SDRH` blobs, host SoC and partitions, efuse window behaviour, LK console/fastboot surface).

- **Offline analysis of Goggles 3 Sparrow2 radio firmware containers (TBIE family):**
  - Documented the full `IM*H` v2 scheme end-to-end: per-file `scramble_key_encrypted` unwrap, payload AES-128-CTR (zero nonce, big-endian counter, single cipher across chunks), self-verification via `plain_cksum` + SHA-256 `payload_digest` — G3 `1400` radio set passes 5/5 images / 7 chunks.
  - Key hierarchy as visible in the headers: fourcc family tag, product-generation tag, per-file content key. G3 and N3 builds carry different generation tags for checksum-identical plaintext (controlled comparison on the `scp` image).
  - Plaintext inventory of the G3 `1400` radio firmware (`ap`, `cp`+`CP2`, `dsp`, `l1c`+`L1C2`, `scp`) — including the first Sparrow2 SCP firmware image — enabling G3↔N3 radio diffs and offline analysis of future G3 releases (RX-side, static).
  - Release lineage inventory (`01.00.0029`–`1300`): 236 unique radio images across 7 releases, including per-release radio `bootloader` (LK stage); each vendor image retains up to ~10 radio-firmware generations.
- **Live over-the-air analog FPV video decode on DJI Goggles 3 (`5805 MHz` A4 NTSC):**
  - Integrated `sdr/fm_cvbs_demod.c` into freestanding static ARM64 `sdr/s2_sdr_daemon.c` (`105,768 B`, zero libc/libm), automatically rendering decoded 640×360 NTSC/PAL video into `sdr-canvas.bin` when H-sync locks (falling back to FFT/waterfall otherwise).
  - Calibrated `fm_cvbs_demod.c` for real over-the-air VTX signals (`hsync_locked`/`missed_hsync` PLL acquisition gate, `0.5*(sync_avg + blank_avg)` plateau midpoint slicing, burst color-killer window `0.014..0.16`); host suite passes (`25.02 dB` PSNR @ `242 fps`, `ALL PASS`).
  - Live-verified `CMD_IQ_STREAM_RAW` (`cmd=13`) at **`25.52 MB/s`** (`8 MiB` in `313.5 ms`), added 35 ms post-lock RFIC settle delay in `tune_5g_sync()`, documented G3 4-chain `RXDFE0..3` 5.8 GHz reception, `bw=4` 2-ant ZOH vs 1-ant packing, and O4 idle `~51 ms ON / 60 ms OFF` duty cycle.
- **Goggles 3 (`e3t_zv902`, fw `01.00.1400`, build `32055`) full live Sparrow2 SDR support:**
  - Added `-DTARGET_G3_1400` build (`s2_ap_hook_g3.bin`), G3 AP/L1C symbol & Band 4 (`5470.5–5969.5 MHz`) patches, auto-detection in `sdr/s2_ap_bringup.py` & `sdr/sparrow2_lk_dump.py`, and target-agnostic `CMD_RESTORE_DIGITAL` (`cmd=14`) in `s2_ap_hook.c` / `s2_sdr_daemon.c`.
  - Fixed Windows `libusb-win32` `MI_04` endpoint selection (`tools/root/adb_enable.py`, `tools/duml/duml/transport.py`) and cross-platform `LkConsole` in `sdr/sparrow2_lk_dump.py`.
  - Verified live on G3 from Windows + WSL2: `27.47 MB/s` USB 3.0 bench, `92–163 ms` R1/R4/R8 lock, `15.36`/`30.72 MSPS` `RXDFE2/3` I/Q capture, 47-ch scan, `OSDR` canvas, and `<100 ms` digital restore.
- **Repository cleanup & English standardization:**
  - Promoted the Sparrow2 SDR stack to top-level [`sdr/`](sdr/README.md).
  - Distilled ~225 research notes into 20 authoritative English documents under [`findings/`](findings/README.md).
  - Pruned unused/one-off scripts, precompiled binaries, internal handoff/agent files, and raw flight logs; kept only ADB root, `safe-restore`, `duml`, and the active UI/SDR mod stack.
- **Sparrow2 L1C / RXDFE & FM-CVBS demodulator:**
  - Decoded L1C `bw_code -> MSPS` table (`0x47670`), `RXDFE_DUMP_CTRL` (`0x71202e64`), and `g_link_ctx` (`0x20052a18`).
  - Added zero-copy `CMD_IQ_STREAM_RAW` (`cmd=13`) in `sdr/s2_ap_hook.c`.
  - Added freestanding NTSC/PAL FM-CVBS demodulator (`sdr/fm_cvbs_demod.c`, host-verified up to `24.96 dB` PSNR / `169.1 fps` @ `15.36 MSPS` and `411.0 fps` @ `7.68 MSPS`).

## v0.1.0 (2026-12-06)

- **Sparrow2 radio die opened on retail N3 (`fw 01.00.0900`):**
  - `gpio0` reset → BootROM `2ca3:0040` → `usbfs`-only `die_probe` `brload` → LK `18d1:d00d` (`eagle-fpga`) and `/dev/ttyS1` interactive console.
  - All 6 Sparrow2 firmware images (`lk`, `scp`, `dsp`, `l1c`, `cp`, `ap`) decrypted live to plaintext (`1.77 MB`).
  - Volatile AP hook (`usb0bulk10`, up to `27.37 MB/s`), `15.36/30.72/61.44 MSPS` 2×2 MIMO `RXDFE2/3` I/Q capture, and Band 4 expansion (`5470.5–5969.5 MHz`).
  - `s2_sdr_daemon` 47-channel 5.8 GHz scanner, `<100 ms` `DIGITAL <-> ANALOG` switch, and `mod_sdr_view.so` / `mod_analog_menu.so` v0.3.0 UI bridge.
- **Root & safe-restore tooling:**
  - N3 `fw 0900` `dji_blackbox` `19/31` RCE client, `sys_perf` hook armer, and G3 `fw 1400` session ADB enabler.
  - 9-gate `safe_restore.py` and `rescue_die.py`.
- **MIT `odji-mods` framework:**
  - `libodji_loader.so` (`flock` crash guard, render health) + `analog-menu`, `sdr-view`, `display-hook`, `menu-inject`, `input-guard`.
