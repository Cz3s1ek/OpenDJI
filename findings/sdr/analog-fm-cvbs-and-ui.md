# Internal Analog SDR Daemon, FM-CVBS Demodulator & UI Bridge

**Confirmed live (N3 fw `01.00.0900` & G3 fw `01.00.1400` + E3T Linux):**
1. **`s2_sdr_daemon` ([`sdr/s2_sdr_daemon.c`](../../sdr/s2_sdr_daemon.c)):** Freestanding static ARM64 daemon (`-nostdlib`, zero libc dependencies) running on the goggles' E3T CPU over `usb0bulk10` (`2ca3:1020`).
   - **47-channel 5.8 GHz hardware scanner:** Sweeps Raceband R1–R8, Band A/B/E/F/H (`5645–5953 MHz`) in ~7 s, writing `scan-results.txt` and updating the 88-bit `scan_mask` in `analog.status` (verified live on N3 and G3, `-91` to `-51 dBm` on G3).
   - **`<100 ms` `DIGITAL ↔ ANALOG` switch:** `set-mode analog` locks the requested 5.8 GHz channel; `set-mode digital` issues target-agnostic `CMD_RESTORE_DIGITAL` (`cmd=14`) to instantly restore stock O4 scan registers (N3 `0x7125331c..28` / G3 `0x71286ab0..c8`), immediately resuming live hopping on both N3 and G3.
   - **Live RF canvas (`sdr-canvas.bin`, `OSDR` header `640×360` ARGB):** Renders 256-point FFT + 120-row rolling waterfall + FM discriminator baseband + R1–R8 bar graph.
   - **shm canvas (POC 1.6, live-verified on G3 2026-12-15):** `--canvas-shm` publishes the same frame into `/data/local/tmp/odji/sdr-canvas.shm` through a seqlock (`canvas_shm.h`); the `.bin` file round-trip goes stale (mtime frozen) while shm is live. The mod-side mmap-first reader (`mod_sdr_view.so`, built with NDK r27c API 28 via the `opendji-mods-builder` docker image) maps the shm at load (`canvas: shared-memory mmap ok`) and blits it 2×-scaled centered into the stock UI's `1920×1080×4` dmabuf surfaces; visually confirmed on-device (canvas HUD `ODJI SDR R1 5658M | … | NTSC BM | H25417 V367 HOLD` and band structure match the pulled `.shm` frame).
     ![Live shm canvas rendered by mod_sdr_view on the G3 display, EXIF-stripped phone photo](assets/g3-shm-canvas-live-5658-2026-12-15.png)
2. **UI mod bridge ([`mods/mods/sdr-view/`](../../mods/mods/sdr-view/README.md) + `analog-menu` v0.3.0 + `menu-inject` + `display-hook`):**
   - `odji_analog_start.sh` deploys everything to `/data/local/tmp/odji/` (zero `/vendor` writes) and starts the full IPC pipeline (`menu.cmd`, `analog.cmd`, `analog-on`, `analog.status`, `sdr-canvas.bin`).
3. **Real-time NTSC/PAL FM-CVBS demodulator ([`sdr/fm_cvbs_demod.c`](../../sdr/fm_cvbs_demod.c), integrated & live-verified on G3 over-the-air):**
   - Freestanding C (zero `libm` dependencies, linked directly into `s2_sdr_daemon`) with amplitude-independent `fast_atan2f` FM discriminator, 450 kHz LM1881-style sync separator + leaky integrator, flywheel PLL phase acquisition (`hsync_locked`/`missed_hsync`) + plateau midpoint slicing (`0.5 * (sync_avg + blank_avg)`), and a fractional `±½` subcarrier comb-notch filter.
   - **Colour killer gated on measured noise, not a fixed window.** The burst is correlated over the back porch and compared against the noise power in the same window (burst power vs `K · 4 · noise / n`), with hysteresis and a bounded chroma gain (`1.0–8.0`) that restores saturation when the radio chain attenuates `3.58 MHz`. Colour lock is cleared when H-sync is lost. A `35 %` chroma band still locks and keeps the bar hues.
   - **Capture-gap line placement.** A USB window starts mid-field, so lines decoded before its first V-sync have no known row. `fm_cvbs_reset_line()` stages them and `place_staged()` addresses them backwards from that V-sync; an overflow discards the batch instead of guessing. Short lines are filled black rather than leaving the previous field's pixels.
   - **Interlace relock.** A second field starts half a line later; when the V-sync lands in the half-line band the next H-sync re-phases once, so 262.5-line input keeps its row alignment.
   - **Vertical-interval blanking.** An equalising/broad-pulse half-line at `32.3–33.5 µs` is drawn black instead of as a torn row.
   - **Dropout repair.** Short holes (≤ 4 rows) are rebuilt from the nearest written rows above and below at field end; long holes keep the previous field's rows rather than being smeared.
   - **PAL colour.** The swinging burst is rotated back to the unswung axis per line (`±45°`) and V is un-inverted on the lines that carry it, so 625i/50 decodes with correct hues instead of as NTSC.
   - **Manual standard.** `set-standard 0/1/2` (`--std auto|ntsc|pal`, and the analog-menu STANDARD row) sets `force_std`; forcing rebuilds the line geometry and chroma LO table immediately, and `auto` resumes detection at the next V-sync. Forced PAL decodes `23.86 dB`, forced NTSC `25.02 dB`.
   - **Live over-the-air G3 (`e3t_zv902`, fw `01.00.1400`) analog FPV video decode:** Located a live `5805 MHz` (Band A4, `-38 dBm`) NTSC VTX (`15,737.70 Hz` H-sync, `corr=0.913` @ `15.36 MSPS` `ant=0x04`); `s2_sdr_daemon --analog 5805 --frames 4` decoded live over-the-air video frames (`ANALOG RX OK freq=5805MHz nf=0x0a3b frames=4 sig=-38dBm hsync=70..154 vsync=1..2 cvbs=1`) directly on the E3T ARM64 CPU into `640×360` ARGB `sdr-canvas.bin`.
   - **Live N3 (`e3t_zv300`, fw `01.00.0900`) B8/R5 check (2026-12-09):** B8 `5866 MHz` analog camera at `-40..-45 dBm` (`ant2` best, `ant` RMS `2171` vs `222`) locked `link=1`, `cvbs=1`, `hsync=100` and rendered an NTSC B/W `640×360` canvas; the picture tore heavily and never locked colour, consistent with the stock `0x0a/0x2b/0xec` gain cycle overloading a strong signal. R5 `5806 MHz` had a `-65 dBm` wideband (~20 MHz) ESP32-C5 signal but no FM-CVBS field; the daemon stayed in spectrum/waterfall. `hold 1` returned `0xe0000004` because the G3 search word does not exist at the same N3 address (see [`analog-receive-cycle.md`](analog-receive-cycle.md)).
   - Host suite (`sdr/test_fm_cvbs.c`, 16 tests, `ALL PASS`):
     - `15.36 MSPS`, 25 dB SNR + colour + ±35 % multipath fade + +180 kHz LO offset: `25.01 dB` PSNR, chroma MAE `0.139`.
     - `15.36 MSPS`, 10 dB snowy long-range FPV: `22.13 dB` PSNR.
     - `7.68 MSPS` (`bw_code=3`), 22 dB luma: `23.80 dB` PSNR.
     - Weak chroma band (`35 %` burst + active chroma): colour locks, `24.77 dB` PSNR, chroma MAE `0.207` against `0.139` nominal.
     - `4 ms` capture gap: `23.21 dB` with `fm_cvbs_reset_line()` vs `9.57 dB` without it.
     - Interlaced 262.5-line input: `25.02 dB`, `1026` H-sync, colour locked.
     - PAL 625i/50 swinging burst: `24.04 dB`, detected as PAL, colour locked, chroma MAE `0.197`.
     - `16.7 ms` windowed feeding with a reset per window: `24.72 dB` vs `25.01 dB` for one long buffer.
     - One-line dropout mid-field: `25.03 dB` (PLL re-locks); dropout repair unit test blends a two-row hole correctly (`170,85` / `85,170`).
     - Vertical-interval line blanking: unit test on a synthetic line (`normal_nonblack=1`, `vbi_black=1`).
   - **MIT test-signal source for an external TX.** `ODJI_DUMP_CVBS=<path>` writes the same composite baseband (int16, 15.36 MSPS) that the suite feeds through FM, and `ODJI_DUMP_IQ16=<path>` writes the FM-modulated I/Q. Any 5.8 GHz analog transmitter can replay them, so decoder measurements can be reproduced without third-party transmitter firmware.

**Untested (scoped):**
- Visual on-device presentation of `mod_sdr_view.so` + `mod_analog_menu.so` inside `dji_glasses` running in the `dji_services` SELinux domain.
- **Retune fence** (live-verified 2026-12-15 on G3 fw `01.00.1400` + E3T Linux, over-the-air `5658 MHz` Raceband R1 VTX at `-28..-66 dBm`): a channel change while a frame is retained holds the last picture with a `RETUNING` HUD until the new channel locks or the fence expires (`set-fence`, default `4000 ms`; `0` disables). Observed: fence arms on retune (`fence=1`, frame held), resolves on lock (`cvbs=1` → `fence=0`, sticky retained, video resumes), expires on timeout (no lock within `fence_ms` → `fence=0`, sticky cleared, meters repaint). HUD text rendered at `(8,8)` during `fence=1` (canvas pixel inspection). Legacy path (`set-fence 0`): no fence, ~0.6–0.9 s delay, re-lock or reset. The hold-the-previous-channel-until-lock behaviour this closes was observed on our own G3 running a proprietary analog receiver plugin, where the old picture stays on screen during retune instead of the scanner; the fence implementation, timeout and HUD are original. Decision helpers in [`sdr/video_state.h`](../../sdr/video_state.h), covered by `test_video_state.c`; daemon wiring in [`sdr/s2_sdr_daemon.c`](../../sdr/s2_sdr_daemon.c) (`video_fence_arm`, fence step in the analog loop).

---

## 1. Visual Evidence

### Live N3 `RXDFE2/3` 15.36 MSPS Spectrum & Waterfall (`5752 MHz`)
![Live Sparrow2 SDR 15.36 MSPS spectrum, waterfall, FM baseband, and R1-R8 bars on N3](assets/n3-sdr-live-spectrum-preview.png)

Rendered directly by `s2_sdr_daemon` on the N3 E3T CPU from live `RXDFE2/3` I/Q samples (`5752 MHz` 802.11 OFDM signal, showing flat-top spectrum, 120-row waterfall bursts, FM discriminator trace, and R1/R6 hardware scan hits).

### Offline FM-CVBS Demodulator Verification (`test_fm_cvbs.c`)
![4-panel FM-CVBS demodulator verification](assets/n3-fm-cvbs-demod-synth-verify.png)

*(Top-left: reference; top-right: 15.36 MSPS 25 dB color + fade + 180 kHz LO offset; bottom-left: 15.36 MSPS 10 dB snowy FPV; bottom-right: 7.68 MSPS `bw=3` luma.)*

---

## 2. IPC Contract (`/data/local/tmp/odji/`)

| File | Producer / Consumer | Purpose |
|---|---|---|
| `menu.cmd` | `mod_menu_inject` → `s2_sdr_daemon` | `"analog"` / `"close"` toggles `analog-on` |
| `analog.cmd` | `mod_analog_menu` → `s2_sdr_daemon` | `set-mode analog band R ch 1 freq 5658`, `set-mode digital`, `search common`, `search all`, `set-antenna ...`, `ant-scan`, `ant-survey`, `capture`, `gate-scan [n]` |
| `analog-on` | `s2_sdr_daemon` / `mod_sdr_view` | Presence opens `analog-menu` and pauses `sdr-view`; holding `BACK >1.2 s` toggles it |
| `analog.status` | `s2_sdr_daemon` → `mod_analog_menu` | `link`, `armed`, `signal_db`, `temp_c`, `frames`, `uptime_s`, `die`, `air_*`, `hsync`, `cvbs`, `stall`, `stall_checks`, `dma_ptr`, 88-bit `scan_mask` |
| `scan-results.txt` | `s2_sdr_daemon` | Full 47/67-channel RMS and estimated dBm scan table |
| `gate-scan.txt` | `s2_sdr_daemon` | `gate-scan` samples of `0x52041018`/`0x5204101c` and the `0x5002005c` DMA pointer across the receive cycle |
| `stall.flag` | `s2_sdr_daemon` | Written when the DMA pointer reads 0 for three checks and the in-daemon restore/re-tune does not recover it |
| `sdr-canvas.bin` | `s2_sdr_daemon` → `mod_sdr_view` | `OSDR` header + `640×360` ARGB frame (scaled 2× to `1280×720` in `dji_glasses` dmabuf) |

The canvas is **sticky**: once the FM-CVBS demod produces a field, the daemon
keeps publishing the analog video canvas (last frame, `HOLD` in the HUD during
a transient unlock) instead of flashing back to the spectrum/meters canvas.
Search and digital changes reset the state. Retuning keeps the last
picture until lock or timeout. File output retains its 16 ms floor.
Shared AP8 video publishes at field completion. The viewer can poll
the sequence every 2 ms and skips unchanged pixels. See [field IDs,
repair counters and presentation limits](n3-bench.md).

---

## 3. Polarization: the goggle antennas are linear

The receive antennas integrated in the N3 and G3 (not externally swappable
without opening the shell) are **linearly polarized**. The earlier note in this
file assumed LHCP; that information came from previous DJI goggle generations
and does not apply to these devices.

What this means on the bench:

- **Linear VTX aligned with the goggle antenna** — no polarization loss.
- **Circular VTX (RHCP or LHCP)** — about **3 dB** loss (half the power) either
  way round. Both senses are attenuated equally, so matching "LHCP" buys
  nothing here.
- **Linear VTX rotated 90°** — a deep null: 20–30 dB or worse.
- A fixed linear-to-linear link is also exposed to polarization rotation from
  multipath; a circular link trades those 3 dB for rotation immunity.

**Bench advice:** fit a **linear whip or dipole** on the analog VTX and align
it with the goggles. A cloverleaf/pagoda still works, but pays the 3 dB.

See [`antenna-paths-and-combos.md`](antenna-paths-and-combos.md) for the full
single-chain and pair map, the MIMO/DIV/COMBINE roles and the live matrices.
Software diversity/combine cannot recover a cross-polarized link.
