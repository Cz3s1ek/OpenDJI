# dji_sys M1 test record — mods and the PC-side DUML wire view

> **Historical record.** The [December 3 correction](#correction-2026-12-03)
> invalidates the original manual relaunch method. The socket counts and
> process observations remain valid. The DUSS capture proposal below was
> never verified in the intended service domain.
>
> This English summary preserves the observations and corrections. The
> original dated record is in Git at `c27c543`, under this same path.
> It includes superseded command transcripts and untested proposals.

## N3 incident on 2026-12-06

The adv24-usb review narrowed several causal claims.

1. **MI4 stalled in the nine-interface USB configuration with ADB.**
   After `boot-adb.sh` selected `rndis,mass_storage,bulk,acm,adb`, requests
   on `IF3..IF7` returned `ETIMEDOUT`. A stale FunctionFS handle in
   `dji_sys` fits the evidence, but the review could not isolate the cause
   (adv24-usb Q2). The 00/82 push sequence continued through the outage
   (0x7e → 0x11b1, roughly 4,400 pushes at 1.6 Hz). The process was alive.
   A service restart restored traffic and reset the sequence from 0x11b1
   to 0x001a. No file descriptor or kernel evidence was committed. Router
   or socket state, mb sockets and a stalled IN endpoint remain possible
   explanations.

   The transport first stalled at **19:41:21**, before the `odji-sys.sh`
   runs at 20:23–20:25. The device responded normally at 20:28–20:29.
   At 20:31:23 the error was a timeout (`ETIMEDOUT`). A lost USB device
   would have produced `ENODEV`. The trigger remains **unknown**. Candidates
   under review included the UDC cycle in `boot-adb.sh`, `odji-sys.sh`
   and the idle path.
2. **A restart through init restored traffic on the bench.** The
   `ctl.stop` and `ctl.start` sequence for `dji_sys` immediately restored
   00/82 pushes without a power cycle.
3. **The reported process kill and bus loss are only correlated in time**
   (adv24-usb Q3). The repository contains neither a trace of the
   `pidof`-based kill in the RCE context nor the contents of `odji-sys.sh`.
   The device responded after the script runs. No committed artifact
   substantiates the report that `lsusb` returned an empty list. A power
   cycle after a kill in that context remains a precaution. The December 3
   `ctl.stop` bench test was safe. The difference remains unresolved.

### Execution domain and loader evidence

A relaunch from ADB via `su` left the process in `u:r:su:s0`. Hooks returned
`EPERM`. No mod loaded in the `LD_PRELOAD` test from `/data/local/tmp`.
The claim that the linker silently skipped the library because executable
mapping failed remains **unproven** (adv24-usb Q4). The binary's error
path is fatal (`CANNOT LINK EXECUTABLE` → `Exit(1)`). The operator saw no
output because it went to `dji_sys-launch.out`. No silent skip path was
demonstrated.

The December 6 test confirmed loading from `/vendor` with lists and logs in
`/data/local/tmp/odji/`. The names in `preload.dji_sys.list` had to match
the vendor filenames exactly, including the hyphen in `mod_duss-probe.so`.
At 19:40 the DUSS probe loaded in `dji_sys`, but hooks returned `EPERM` in
`su:s0`. The transport stalled before verification in `dji_services`.
The repository does not attribute `seen=409 match=0` to a specific process
(adv24-usb Q5).

## Original test objective

The UI process exposes device-side DUML to `duml-probe`. PC-side traffic
passes through the mb sockets managed by `dji_sys`. Of the 14 sockets, three
belong to the router itself and disappear when it stops. The goal was to
observe PC-side DUML without disturbing the UI. The alternative,
`sdrs_agent`, had no known parent or init rc entry.

The December 3 bench test (`analysis/goal-status-2026-12-03.md` #30/#32)
confirmed that stopping the service removed only the three router sockets.
The UI and its mods survived. Restoring `dji.system_service` to 1 brought
back all 14 sockets. The target was `/system/bin/dji_sys`, a root service
defined in `dji_system.rc` with the `dji.system_service=1/0` trigger.
At the time of the original plan, nobody had run `duml-probe` in that process.

### Original M1 plan (superseded)

The plan assumed root ADB, a working UI-M1 session and a running
`field_daemon`. It reused the loader and probe from `install_mods.py`
under `/data/local/tmp/odji/`. The intended checks were as follows.

| Stage | Expected observation |
|---|---|
| Baseline | 14 sockets under `/data/local/tmp/` |
| Service stop | 11 sockets and no stray router process |
| Manual relaunch | The UI-M1 environment applied to the router with only the DUML probe selected. UI-specific mods such as resource redirect were excluded |
| Verification | The process maps showed the loader and `mod_duml_probe.so`, the sockets returned and PC traffic produced entries in `/data/local/tmp/odji/duml-probe.log` |
| Recovery | Init restored stock `dji_sys` and all 14 sockets |

### Risks and limits

- **Do not interrupt shutdown.** `dji_sys` orchestrates power-off. The
  decompilation contains eight `system("…power off cmd to sdrs_agent…")`
  calls. Restarting the service does not reset the die. The bench test
  took place while the device was running
  (`analysis/die-wire-path-sdrs-agent-2026-12-02.md` §6).
- M1 used process environment changes only. Restarting the service through
  init cleared them. The test made no writes to `/system`.
- Stock `dji_sys` runs as root in its own SELinux domain. The original plan
  considered a possible `dlopen` denial for files under `/data/local/tmp`
  based on the UI case in `su:s0` (`analysis/track-g-linked-2026-12-03.md`).

## First attempt on the evening of 2026-12-03

Stopping the service reduced the socket count from 14 to 11 as expected.
A manual `nohup` relaunch with the loader and `mod_duml-probe.so` resulted
in a **fork storm**. The router acts as a fork server for duss44 workers.
The logs showed at least three loader starts (PIDs 12548, 12600, 12603,
13201–13219 and others). Each worker inherited the preload, loaded all five
mods, wrote to the same logs and exited with the ADB shell. The socket
count stayed at 11.

**Recovery succeeded.** Init restored stock `dji_sys` and **14/14 sockets**
when `dji.system_service` returned to 1. The UI (PID 2111) was unaffected.
There were no writes to `/system`.

### Loader v2

The device received v2 around 21:4x that evening. The loader preserved the
original behavior for `dji_glasses`, which loads all shared libraries in the
mods directory. Other executables use `preload.<exe>.list`, with one basename
or absolute path per line. A missing list means zero mods. A live test with
`/system/bin/sh` logged `mods: none for sh` without a list and individual
skip entries with a list. The UI (PID 2111) retained the old loader mapping
until the next UI-M1 session.

The proposed follow-up required a decision at the bench because it would
interrupt the router again. The expected result was 14 sockets, a probe
in the main process and zero mods in the workers. It remained unclear
whether the main process or the workers owned the mb sockets and where
PC-side traffic would appear in `duml-probe.log`.

**Finding at this stage.** The December 3 `nohup` M1 attempt failed during
the fork storm and ADB teardown. Per-process lists with `setsid` detachment
had yet to be tested on `dji_sys`.

## Second attempt that evening

With `mod_duml-probe.so` listed by basename in `preload.dji_sys.list`, the
`setsid`/`nohup` relaunch still left 11 sockets. **No loader entry identified
`exe dji_sys`.** Children created by `system()` (`sh` and
`cat /data/dji/amt/state`) did receive the loader. The entries
`mods: none for sh/cat` in `loader.log` confirmed that v2 filtering worked.

The main process (1.7 MB ELF at `/system/bin/dji_sys`) never logged a
constructor call with the preload intact. Initial hypotheses included a
transition to `dji_services` that cleared or denied the preload from
`/data`, or a shell re-exec before constructor logging. The team had no
`lt-logd`/AVC confirmation. The correction below supersedes the transition
hypothesis.

The second recovery restored **14/14 sockets** through init. The UI
(PID 2111) survived throughout. The display lit up (2047) during the test
and the daemon dimmed it again.

**Finding at this stage.** Environment-based preloading had not produced a
working M1 session in `dji_sys` on December 3. Workers correctly loaded no
mods. The notes listed AVC logging with the display on, a wrapper under
`/data` with a compatible context and service property timing as untested.
An earlier `runcon` attempt had been denied.

## Correction 2026-12-03

The adversarial review in
`analysis/n3-domain-preserving-injection-2026-12-03.md` §1 **invalidated
the manual M1 relaunch from a su shell**. The binary inherited `su:s0`,
which lacks DCS/dudd access. This explains the user's “connection failed”
dialog around 21:3x. All three evening relaunches ran in that domain,
regardless of socket or fork behavior.

The review identified init as the known way to preserve the service domain
on the retail N3. The four alternatives in the referenced analysis remained
open questions. The bench measurements, fork storm and socket counts above
still stand. The original interpretation missed the execution domain.

## DUSS probe for WMS message `0x510003`

**Host test passed. On-device capture in the intended domain remains
unverified.** The original proposal used `mod_duss_probe.so` to observe
`duss_event_handle_one` in `libduml_frwk.so`. Its forwarding trampoline
(`hookkit.h`) logs the DUSS header and records the WMS link table payload
for `msg_id=0x510003` before calling the original function.
The host test reported `test_duss_probe: OK`.

The proposed automated test in `mods/host/duss_capture.py` defaults to
`--plan`, which requires no confirmation and makes no changes. The planned
live test covered the service stop, loader session, wait for the message,
retrieval, parsing and recovery in a `finally` block. Its manual equivalent
assumed the superseded M1 method above.

The original acceptance criteria included a DUSS-only mod list, a restored
stock router and the following evidence.

- `/data/local/tmp/odji/duss-probe.log` would show
  `hooked duss_event_handle_one @ …` and `0x510003 from=… len=… payload[…]`.
- `/data/local/tmp/odji/duss-0x510003.bin` would contain the captured payload.
- The offline command `python3 mods/host/duss_link_table.py --raw duss-0x510003.bin`
  would report the header, `nports`, `sum_bitrate`, `avg_bitrate` and candidate
  values for TLV tags `0x0100`–`0x0103`.

### If the router does not see the message

The probe covers receive (`duss_event_handle_one`) and send
(`duss_event_send`). The sender is `dji_network` (`wms_start_event`).
The alternative proposal to observe the outgoing report there could disrupt
WMS and the link and would require the owner to be present.

The shutdown warning applies throughout. The proposed tests assumed a
running device, no writes to `/system` and recovery through init.
