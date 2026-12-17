# ZV900 Ghidra Pass — Coverage & Key Functions

**Status: ✅ full offline pass completed 2026-12-13.** All 9 host E3T binaries,
all 132 unique Pigeon rootfs ELFs, and the ARM raw images were imported and
analyzed with Ghidra 12.2 (Java 21). The three custom DSP images are not
supported by a Ghidra processor and were not analyzed as code.

> **Safety:** fully offline. No USB/ADB, no flash, no vendor binaries or keys in
> the repository. Outputs live under `/tmp/opencode/zv900/ghidra_out/` on the
> bench machine.

---

## 1. Coverage

| Group | Files | Programs | Notes |
|---|---:|---:|---|
| Host E3T binaries | 9 | 9 | `dji_sys`, `dji_sdrs_agent`, `dji_blackbox`, `dji_amt`, `duss_shell`, `dji_mb_ctrl`, `libduml_frwk.so`, `libduml_hal.so`, `brload` |
| Pigeon rootfs ELFs | 132 | 132 | all unique ELFs: `dji_sys`, `dji_hdvt_gnd`, `dji_amt`, `dji_blackbox`, `duss_shell`, `dji_mb_ctrl`, `libduml_*`, `libdji_*`, kernel modules, system tools |
| Raw ARM images | 6 | 6 | `TZOS`, `vmlinux` (decompressed zImage), `RTOS`, `M0IM`, `BLLK`, `BLFA` |
| DSP images | 3 | 0 | `X164`, `X450`, `X451`: CEVA-X family DSP, no Ghidra processor ([`../dsp/`](../dsp/README.md)) |
| **Total** | **147** | **147** | **139,550 functions** (Ghidra count incl. thunks/external) |

Raw load addresses: `TZOS` `0x1F600000`, `vmlinux` `0xC0008000`, `RTOS`
`0x10020000`, `M0IM` `0x0FFFC000`, `BLLK` `0xFAB80000`, `BLFA` `0xFABAE000`.
Ghidra reports the function addresses already rebased to those values.

### Key binaries and function counts

| Program | Language | Functions |
|---|---|---:|
| `normal_vmlinux.bin` | ARM:LE:32:v7 | 23,502 |
| `cp_RTOS.bin` | ARM:LE:32:v7 | 6,659 |
| `host_libduml_frwk.so` | AARCH64 | 2,981 |
| `host_dji_sys` | AARCH64 | 1,977 |
| `host_dji_sdrs_agent` | AARCH64 | 953 |
| `host_libduml_hal.so` | AARCH64 | 1,668 |
| `pigeon libduml_frwk.so` | ARM:LE:32:v8 | 3,210 |
| `pigeon dji_sys` | ARM:LE:32:v8 | 1,628 |
| `pigeon libduml_hal.so` | ARM:LE:32:v8 | 1,607 |
| `pigeon dji_hdvt_gnd` | ARM:LE:32:v8 | 944 |
| `pigeon dji_blackbox` | ARM:LE:32:v8 | 603 |
| `pigeon dji_amt` | ARM:LE:32:v8 | 308 |
| `pigeon duss_shell` | ARM:LE:32:v8 | 303 |
| `host_dji_blackbox` | AARCH64 | 585 |
| `host_dji_amt` | AARCH64 | 300 |
| `host_duss_shell` | AARCH64 | 253 |
| `pigeon dji_mb_ctrl` | ARM:LE:32:v8 | 126 |
| `normal_TZOS.bin` | ARM:LE:32:v7 | 1,174 |
| `bootarea_BLLK.bin` | ARM:LE:32:v7 | 431 |
| `cp_M0IM.bin` | ARM:LE:32:v7 | 15 |

---

## 2. Key functions recovered

The Ghidra summaries independently confirm the hand analysis in
[`pigeon-sdr-command-map.md`](../sdr/pigeon-sdr-command-map.md):

| Function | Program | Why it matters |
|---|---|---|
| `hdvt_sdr_debug_read` / `hdvt_sdr_debug_write` | Pigeon `dji_hdvt_gnd` | the SDR debug read/write surface (`SDR_AP_CMD_SDR_DEBUG_READ/WRITE`) |
| `hdvt_send_cmd_to_cp` | Pigeon `dji_hdvt_gnd` | the `0xFEEDFACE` AP→CP frame writer |
| `sys_run_cmd` / `popen_run_cmd` | Pigeon `dji_sys`, host `dji_sys`, `libduml_frwk` | command execution helpers (fixed/format strings in `dji_sys`) |
| `duss_event_register_dynamic_command` | Pigeon/host `dji_sys`, `libduml_frwk` | dynamic DUSS command registration |
| `amt_alloc_and_run_task_thread` | Pigeon/host `dji_amt` | AMT `cmdstr` → `popen` root-exec path |
| `log_expo_generate_todo_list` | host `dji_blackbox` | second-order filename→shell sink (`tar|pv|pigz`) |
| `boot_verify_init` | `bootarea_BLLK` | LK SE-LCS/partition gate |
| `duss_mb_create_route_table` | Pigeon services | route-table setup |
| `duss_event_send_sync` | Pigeon services / `duss_shell` | DUSS message send |
| `secure_debug` paths | Pigeon `dji_amt`/`dji_sec`/`dji_sys`, `libdji_secure` | AMT/factory auth |
| `sa_relay_init` / `sa_relay_task_entry` / `sa_relay_bulk_channel_deactive` | host `dji_sdrs_agent` | the die relay (liveview + bulk channels) |
| `sdrs_bulkmt_v2_channel_{active,read,write,parse}` | host `dji_sdrs_agent` | the bulk-multichannel v2 transport on the die interface |
| `sa_switch_multi_firmware` / `sa_relay_route_switch` | host `dji_sdrs_agent` | the boot-time `multi_type` firmware re-link + route switch |
| `duss_hal_gpio_set_value` / `duss_hal_gpio_set_direction` | host `dji_sdrs_agent` | the `gpio0` die reset that starts the BootROM/LK path |

---

## 3. Outputs and reproduction

Outputs (local, not committed):

```text
/tmp/opencode/zv900/ghidra_out/<program>.summary.txt   # program, functions, symbols, interesting strings
/tmp/opencode/zv900/ghidra_out/<program>.decomp.c      # selected decompiled functions
```

The bench used a local post-script, `tools/ghidra/ExportSummary.java`.
The script is absent from this checkout. The command below records the original environment.
The three input lists (`ghidra_host.list`, `ghidra_pigeon_key.list`,
`ghidra_pigeon_rest.list`) and the raw commands are in the bench scratch area;
the general form is:

```sh
JAVA_HOME=/usr/lib/jvm/java-21-openjdk \
PATH=/usr/lib/jvm/java-21-openjdk/bin:$PATH \
GHIDRA_OUT=/tmp/opencode/zv900/ghidra_out \
/opt/ghidra/support/analyzeHeadless /tmp/opencode/zv900/ghidra_proj host \
  -import $(cat ghidra_host.list) \
  -postScript ExportSummary.java -scriptPath tools/ghidra \
  -analysisTimeoutPerFile 300 -deleteProject
```

Raw ARM images use `-loader BinaryLoader -loader-baseAddr <addr> -processor
ARM:LE:32:v7` (see the raw script in the scratch area). The DSP images have no
matching Ghidra processor; they remain a static-data analysis target.

---

## 4. Limitations

- Ghidra's function count includes thunks/external stubs; it is a coverage
  metric, not a count of unique functions.
- The DSP images (`X164`, `X450`, `X451`) are CEVA-X family DSP code (see
  [`../dsp/README.md`](../dsp/README.md) for the ISA/tooling reference); no Ghidra
  language exists. They are imported as data only (or skipped).
- The host and Pigeon binaries are stripped; function names are Ghidra
  `FUN_*` except where dynamic symbols/strings identify a routine.
- The pass is offline; live behavior is in
  [`pigeon-zv900-architecture.md`](../sdr/pigeon-zv900-architecture.md) and the
  Antigravity live-root thread.

---

## 5. Full function index (2026-12-13)

The narrative pass above exported only the first 60 functions per program
(`ExportSummary.py` caps at `count >= 60`), which is fine for reading hot
paths but useless as an index. A second, complete pass was run over the same
148 programs with `ExportIndex.java`:

- every function is decompiled (not just the first N), body normalised
  (comments and whitespace stripped) and hashed with SHA-256
- output: one row per function, `binary,addr,addr_hex,size,hash,name`
- project: `~/builds/ghidra-zv900/zv900index`, niced, ~2 h wall clock

| Metric | Value |
|---|---:|
| Programs | 148 |
| Functions | 117,761 |
| Named symbols (non-`FUN_*`/`thunk_*`) | 87,899 |
| Functions that failed to decompile | 16 (0.01 %) |
| Index size (gzip) | 5.9 MiB |

Largest trees: `libLLVM.so` 23,882 functions, `libduml_fastrtps.so` 7,450,
`simpleperf32` 6,696, `libicuuc.so` 4,001, `busybox` 3,894.

Published as
[`findings/reversing/index/zv900-0105.csv.gz`](../reversing/index/zv900-0105.csv.gz)
with the coverage table in [`findings/reversing/FUNCTION_INDEX.md`](../reversing/FUNCTION_INDEX.md).

**Scope warning:** this index covers **one release tree**, the build on the
bench unit (V01.05 / 10.00.70.96). It is not a per-release matrix: the public
packages are `UFIE`-sealed and contain no plaintext ELF at all (see
[`zv900-firmware-matrix.md`](zv900-firmware-matrix.md#catalog-wide-payload-scan--no-version-is-extractable-2026-12-13)),
so versions other than the one on the unit cannot be indexed without the key.

