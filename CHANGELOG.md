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
  [`docs/guides/g2-analog.md`](docs/guides/g2-analog.md) and
  [`findings/sdr/pigeon-zv900-architecture.md`](findings/sdr/pigeon-zv900-architecture.md).

[Earlier unreleased changes](archive/changelog/2026-12.md)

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
