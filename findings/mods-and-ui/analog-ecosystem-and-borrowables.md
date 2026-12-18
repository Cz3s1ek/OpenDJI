# Analog Ecosystem: What Other Groups Have, and What We Can Adopt

**Status: ⚠️ survey of public work, not verified on OpenDJI hardware.**

Read 2026-12-09 from the projects' own repositories and pull requests. Nothing here is
copied into this repository: the survey exists to decide what to re-implement clean-room and
what to document. Every claim is the originating project's, on its own unit.

---

## 1. The projects

| Project | Licence | What it is |
|---|---|---|
| **tinkerglass** (PR #84, `MacieGx:feat/analog-video`) | AGPL-3.0 | A complete analog path inside a general mod platform: a receive-only Cortex-M7 program, a picture service, panel pacing, stock-UI integration, recording |
| **tinkerglass-upstream** (`dmitrii-galantsev`, `stack` branch) | AGPL-3.0 | Rolling build of the stack with the analog and dual-antenna work on top |
| **AnalG3N** (`0x796935` GitHub, `yi5` on Codeberg) | MIT (fork of OpenDJI) | An OpenDJI fork that pushed the analog path hard: quarter-field TBC, OLED VSync genlock, zero-queue USB3, NEON, DVR, installer |
| **MacieGx/OpenDJI** (fork branches) | MIT (fork of OpenDJI) | Two documents worth reading: G3 `01.00.1600` recon and the "Select Aircraft" menu RE |

The AGPL projects can only contribute **ideas**. AnalG3N and the documented OpenDJI fork are
MIT-compatible, but this repository still prefers a clean-room rewrite over lifting files.

## 2. How tinkerglass does the analog path

The clearest published description of a full implementation. Worth reading as a design, not
as code:

| Stage | Mechanism |
|---|---|
| Radio ownership | Restart the radio the way DJI's service does, add a small program to free RAM of the application core; O4's search keeps running but is pointed at our channel |
| Channel table | One table in radio RAM changed so the search accepts all analog channels; restored by restarting the radio with DJI firmware |
| Transport | Phase samples over a USB channel the firmware leaves unused, `15.36 M/s` |
| Antennas | All four receivers at once, each with a power meter; the strongest non-clipping one is chosen every millisecond; the samples before and after a switch are joined in phase |
| Picture | DC removal, FM demod, line-by-line decode and scale, written to the video plane below the stock UI |
| Panel | Lines written into the picture 1–2 ms before the panel draws them; the panel is paced to the camera field rate within a few ppm; whole fields as a fallback after three failures |
| Service | Owns the radio from O4 exit to return; the picture or a search runs as a child that is restarted; four failures restart the radio with stock firmware |
| Stock UI | A preload adds the ANALOG row, hides O4 items, and passes Record to DJI's recorder |

Reported numbers: NTSC colour at 60 fields/s, ~`27 ms` glass-to-glass, `10 MHz` receiver
bandwidth, gain changes costing `6–30 ms` of picture, PAL tested only with synthetic signals.

## 3. How AnalG3N pushes the pipeline

The most aggressive optimisation of the same OpenDJI base. These are the ideas with the
largest measurable effect:

| Idea | Reported effect |
|---|---|
| Quarter-field **beam-racing TBC** (4 strips, 2-line overlap) | `~5 ms` PAL / `~4.2 ms` NTSC RF wait per strip instead of a full field, `33.65 dB` |
| Rolling half-field TBC + AArch64 NEON demod | Higher field rate, fewer stale queues |
| Zero-queue USB3 daemon: 1 MiB lock-free baseband ring + futex wakeups | Removes a 2-slot field FIFO and its `25–45 ms` of queue latency |
| M7 hook: `32 × 8 KiB` slots + coalescing (up to 32 KiB per DWC3 transfer) | `0.533 ms` per slot instead of `2.13 ms` |
| Panel capability gate + VSync genlock (G3 100 Hz only) | Phase-locks the OLED to the strip completion; N3 60 Hz is excluded |
| TNR, 2D PAL delay comb, QUALITY COLOR / FAST B/W / RAW CLR, 4:3/16:9 | Picture controls and a cheaper fast mode |
| Reboot-persistent boot hook through a `DT_NEEDED` slot | Survives reboot without a `/system` write (G3-specific vector) |

## 4. What we can adopt

### Documentation (low risk, high value)

1. **A mod contract with cross-processor images.** tinkerglass' `build.images` is the clean
   idea: a mod can ship a raw image for another processor (the radio's M7) next to its
   Android code. Our `mods/manifest.toml` has no such concept; adding an `images` field and a
   documented deploy path would make the M7 hook a first-class mod artefact.
2. **Safety invariants and a recovery ladder.** tinkerglass' `docs/safety.md` states
   invariants ("we write only X", "every failure ends with stock running") and a five-level
   recovery ladder with a health check. Our safety rules are prose; an invariant table with
   the enforcing code and test would be stronger.
3. **A device contract as the single source of truth.** Their `contract/device.json` drives a
   generated C header and the TypeScript client. Our paths (`/data/local/tmp/odji`, the
   daemon IPC files, the mod folders) are repeated in several scripts and docs; one contract
   file would remove the drift.
4. **A compatibility matrix.** Firmware × standard × bandwidth × feature, with what was
   actually tested. We have the raw data in the findings; a single table would answer most
   "does this work on my unit" questions.
5. **A latency budget.** Glass-to-glass broken into capture, transport, demod, canvas and
   panel. The numbers exist in the projects; a shared table with method would let us compare.

### Features (clean-room, ordered by value per risk)

| Feature | Why | Risk |
|---|---|---|
| Panel pacing to the camera field rate | The largest latency win; removes the full-field buffer | Medium: panel timing ioctls are firmware-specific |
| Per-millisecond antenna pick with phase-joined switching | Better than per-frame diversity on fades | Medium: hook change, needs hardware |
| Torn-line replacement from the previous field | Hides Wi-Fi bursts for a field or two | Low: extends the existing row map |
| QUALITY COLOR / FAST B/W, 4:3/16:9 | Useful on weak links, cheap to add | Low: decoder + blit options |
| 10/20 MHz channel bandwidth | Matches real analog VTX bandwidth | Medium: radio filter config |
| Cross-processor `build.images` | Packages the M7 hook as a mod | Low: packaging |
| H.264 recording from raw | Shrinks recordings ~8× | Medium: OMX encoder work |
| USB transfer-size repoint (`~31 → 94/190 MB/s`) | Fewer, larger capture windows | Medium: radio RAM buffers |

### What not to adopt

- Any AGPL code or text. Ideas only.
- Cross-device assumptions about vendor libraries. See the [revised N3 evidence](../root-and-security/n3-root-and-persistence.md#3-vendor-so-dt_needed-carrier-survey-2026-12-08).
- Anything that writes `/system` or a boot-critical `/vendor` file.

## 5. Concrete next steps in this repository

1. `tools/gate_stats.py` (added with this note) turns a `gate-scan.txt` into period, duty,
   chain lockstep and stall counts, so the receive-cycle claim can be re-measured by anyone.
2. Add an `images` field to `mods/manifest.toml` and document the M7 image as a mod artefact.
3. Add a compatibility matrix to `findings/README.md`.
4. Implement torn-line replacement on top of the existing `row_written` map.
5. Prototype panel pacing behind a flag; it is the only item that needs display-timing work.

## 6. Sources

- `tinkerglass-org/tinkerglass` PR #84 (`mods/analog/README.md`, `docs/mods.md`,
  `docs/safety.md`, `contract/device.json`).
- `dmitrii-galantsev/tinkerglass-upstream` (`stack` branch, `STACK.md`).
- `0x796935/AnalG3N` (`CHANGELOG.md`, `findings/`, `sdr/`, `mods/`).
- `MacieGx/OpenDJI` (`findings/root-and-security/g3-1600-recon.md`,
  `mods/RE-aircraft-switch.md`).
