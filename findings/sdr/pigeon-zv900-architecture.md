# Pigeon (ZV900 Goggles 2) — SDR Die Architecture, Boot Chain & Plaintext Firmware Map

**Status: ✅ live identity, USB map, volatile Pigeon ADB root, RTA7 IQ ring,
on-die `FM_S8` (`bulk10`), Route C `VIDEO0` display, and `--restore` verified on
the bench ZV900 (2026-12-12..14); ✅ offline plaintext decryption and
reproducible image patching of every Pigeon image.**

This is the Goggles 2 (`ZV900`) counterpart to
[`sparrow2-architecture.md`](sparrow2-architecture.md). The radio die is **not**
Sparrow2: it enumerates as `2ca3:5002` **`pigeon`**, runs its own ARMv7 Linux,
and carries a different firmware container set. The boot ROM / LK USB IDs are
the same family (`2ca3:0040` → `18d1:d00d`), so the Sparrow2 volatile-bringup
methodology ports; the payloads, partitions and core layout do not.

> **Scope:** personally owned hardware, receive-only RF. Nothing here writes
> flash or touches OTP/efuse. The live experiments in this document are
> read-only unless explicitly marked as a bench plan.

---

## 0. TL;DR

| Question | Answer |
|---|---|
| What is the Goggles 2 radio die? | `2ca3:5002` **`pigeon`**, USB 3.0 `5000 Mbps`, 11 interfaces (2 RNDIS + 9 vendor bulk) |
| Is it Sparrow2? | **No.** Sparrow2 is `2ca3:1020` (N3/G3). Pigeon is a separate Linux/ARMv7 SoC with AP0/AP1 + DSP0–2 + RTA7 + M0 |
| What runs on it? | Linux `4.9.130-rt125` ARMv7 (Cortex-A7), 512 MB, Android-6-style initramfs, SELinux enforcing, `ro.debuggable=1` |
| How is it booted? | Host `dji_sdrs_agent` pulses `gpio0` → BootROM `2ca3:0040` → `brload bootarea.img` → LK `18d1:d00d` → fastboot flashes 7 partitions |
| Can the firmware be read offline? | **Yes.** `normal.img` / `cp.img` / `info.img` are `IM*H` v2 `PRAK`/`TBIE`; the public o-gs `TBIE-2020-02` key unwraps the content key, and `plain_cksum` verifies 3/3 images |
| What is inside? | Pigeon Linux (`TZOS`, `KERN`, `LRFS`, `LDTB`) and the SDR cores (`RTOS`, `M0IM`, `X164`, `X450`, `X451`, `SHRI`, `PHYS`, `RFNV`) |
| What is the SDR owning surface? | `dji_hdvt_gnd` exposes `hdvt_sdr_debug_read/write` and `SDR_AP_CMD_SDR_DEBUG_READ/WRITE` (processor source, data type, address, value) plus scan/select/role/analog commands |
| Why is ADB off? | `setup_usb.sh`: `mp_state=production` **and** (`secure_debug=0` or no `secure_debug`) → USB config without `adb` |
| What is the easiest live path? | Enable ADB on the Pigeon (set `sys.usb.config` to include `adb`), or use the `SDR_AP_CMD_SDR_DEBUG_*` DUSS path; the Pigeon UART shell is on its `ttyS0`, not on the host's `ttyS1` |

---

## 1. Identity and USB map (live)

Bench unit: `e3t_zv900`, `fw` build `10.00.81.84`, Android 9 host, kernel
`4.9.130-rt125`, rooted (`u:r:su:s0`). The internal radio die is on the host's
xHCI bus `2-1`:

| Property | Value |
|---|---|
| VID:PID | `2ca3:5002` |
| Manufacturer / product / serial | `DJI` / `pigeon` / `pigeon` |
| `bcdDevice` | `0409` |
| Speed | `5000` Mbps (USB 3.0) |
| Interfaces | 11 |

| Interface | Class | Endpoints | Role |
|---|---|---|---|
| `1.0` | `e0/01/03` RNDIS Communications Control | `0x82` | Pigeon RNDIS control |
| `1.1` | `0a/00/00` RNDIS Ethernet Data | `0x01` / `0x81` | Pigeon RNDIS data |
| `1.2` | `ff/43/01` vendor BULK | `0x02` / `0x83` | bulk channel 2 |
| `1.3` | `ff/43/01` vendor BULK | `0x03` / `0x84` | bulk channel 3 |
| `1.4` | `ff/43/01` vendor BULK | `0x04` / `0x85` | bulk channel 4 |
| `1.5` | `ff/43/01` vendor BULK | `0x05` / `0x86` | bulk channel 5 |
| `1.6` | `ff/43/01` vendor BULK | `0x06` / `0x87` | bulk channel 6 |
| `1.7` | `ff/43/01` vendor BULK | `0x07` / `0x88` | **bulkmt_v2 log mux** |
| `1.8` | `ff/43/01` vendor BULK | `0x08` / `0x89` | bulk channel 8 |
| `1.9` | `ff/43/01` vendor BULK | `0x09` / `0x8a` | bulk channel 9 |
| `1.10` | `ff/43/01` vendor BULK | `0x0a` / `0x8b` | bulk channel 10 |

`/system/etc/dji.json` pins the log mux to **interface 7**, `ep_in 0x88`,
`ep_out 0x07`, `vid 2CA3`, `pid 5002`. The multiplexed log channels are
`mt_chnl_id` 1–7: `rta7_log`, `dsp0_log`, `dsp1_log`, `dsp2_log`,
`pigeon_ap_log`, `cp_crash`, `pigeon_ap_crash`. The host agent holds the
interfaces through `usbfs`, which is why the kernel `rndis_host` driver does not
bind and the host `usb0` stays down while `dji_sdrs_agent` runs.

Live proof (read-only):

```sh
adb shell 'for d in /sys/bus/usb/devices/2-1; do
  cat $d/idVendor $d/idProduct $d/product $d/speed; done'
# 2ca3 5002 pigeon 5000
```

---

## 2. Boot chain (live `dji.json` + Pigeon boot log)

`/system/etc/dji.json` → `sdrs_agent_service/configuration`:

```json
"reset_pin": {"group": 0, "port": 0, "index": 0},
"bootctrl": {
  "usb": {"dev_path": "/sys/bus/usb/devices", "bus": 1,
          "btrom_pid": "0040", "btloader_pid": "d00d"},
  "image": {
    "brload": "/vendor/modem_firmware/pigeon/bootarea.img",
    "fastboot": [
      {"gpt": "modem-pub_key",   "image": ".../bootarea.img"},
      {"gpt": "modem-share_info","image": ".../info.img"},
      {"gpt": "modem-rta7_nvram","image": "/cali/sdr/nvram/rta7_nvram_r2.bin"},
      {"gpt": "modem-rf_nvram",  "image": "/cali/sdr/nvram/rf_nvram.bin"},
      {"gpt": "modem-amt",       "image": "/cali/sdr/nvram/amt.bin"},
      {"gpt": "modem-package",   "image": ".../cp.img"},
      {"gpt": "modem-normal",    "image": ".../normal.img"}
    ]
  }
}
```

The stock helper scripts confirm the same sequence:

```sh
# /system/bin/get_upload_pigeon_0.sh (host side)
setprop dji.sdrs_agent_service 0
echo 0 > /sys/class/gpio/export
echo out > /sys/class/gpio/gpio0/direction
echo 0 > /sys/class/gpio/gpio0/value; sleep 1
echo 1 > /sys/class/gpio/gpio0/value
/system/bin/brload /tmp/encrypt/bootarea.img
/system/bin/fastboot flash cmpu_kdr /tmp/encrypt/pro_prak.pub.mon
/system/bin/fastboot get_staged /tmp/encrypt/upload.bin
```

`bootarea.img` is **188,416 B** (0x2E000), larger than Sparrow2's 131,072 B.
The BootROM and LK PIDs are the same (`0040` / `d00d`), so the existing
`brload`/`usbfs`/LK methodology is the starting point. Host-side context from
the archive's static RE of `dji_sdrs_agent` (`sa_bootctrl_task_entry` /
`sa_bootctrl_uevent_sync`): the agent reads
`/sys/bus/usb/devices/<bus>-1/idProduct`, skips the reset if the die is already
`0x1020`, catches `2ca3:5002` separately as **Pigeon 1**
(`report_pigeon_state_2_wlm`; the same PID is the Pigeon 1 fallback in
`wl_prot_vdec_create`), and completes the cold-start chain with
`/dev/.pigeon_bringup_done`. See
[`analysis/sparrow2-sdrh-and-boot-protocol-2026-12-06.md`](https://github.com/LAP87/OpenDJI-archive/blob/main/analysis/sparrow2-sdrh-and-boot-protocol-2026-12-06.md).
The Pigeon boot log
(`/blackbox/sdrs_log/serial_log/UART*.log`) shows the die side:

```
OF: fdt:Machine model: DJI Pigeon ZV900
Linux version 4.9.130-rt125-gcc9451ceb ... #1 SMP PREEMPT Wed Feb 26 12:29:23 CST 2025
CPU: ARMv7 Processor [410fc075] revision 5 (ARMv7)
Kernel command line: console=ttyS0,921600 mem=512M vmalloc=384M
  ... androidboot.hardware=pigeon mp_state=production
  ... security=selinux androidboot.selinux=enforcing
  ... androidboot.hw_version=14.03.07.00
```

The host's `/dev/ttyS1` at 921600 is wired to the Pigeon's **`ttyS1`**
(the `sec-console-1` log UART), not to the Pigeon's `ttyS0` console. Writing
`id` to the host `ttyS1` (and to `ttyS0`/`ttyS2`/`ttyS4`) produced no shell
output on the bench. The Pigeon's `service console /system/bin/sh` is attached
to `/dev/console` = `ttyS0`; that physical UART is not exposed on the host.

### 2b. Live volatile LK bringup (2026-12-12)

The Pigeon bootloader is reachable without a Pigeon-side patch and without a
service-domain exec:

| Step | Result |
|---|---|
| Stop `dji_sdrs_agent`; `gpio0` `0 → 1 s → 1` | BootROM **`2ca3:0040`** on bus `1-1` |
| `sdr/die-usb/die_probe` (raw usbfs) `brload /vendor/modem_firmware/pigeon/bootarea.img` | `enuflag sent`, `got 'D'`, `header sent`, `got 'J'`, `image sent (188416 bytes)`, `got 'I'`, **`brload OK`** |
| Wait | LK **`18d1:d00d`** on bus `1-1` |
| `DIE_PROBE_ALLOW_SEND=1 die_probe <lk-node> fbgetvar` | `INFOversion:0.5`, `INFOserialno:0x123456`, `INFOkernel:lk`, `INFOproduct:eagle-fpga`, `OKAY` |
| `fboem help` / `fboem device-info` / `fbraw get_staged` / `fbraw stage` | `FAILunknown command` — the Pigeon LK has **no** DJI `oem`/`stage`/`get_staged` extensions |
| UART console | no response on host `ttyS1`/`ttyS0`/`ttyS2`/`ttyS4`; the Pigeon LK console is not on the host's exposed UARTs |
| Restore | with the agent running, pulse `gpio0` again; the agent re-runs `brload` + fastboot and the die returns to `2ca3:5002` in ~10 s (verified twice) |

The Pigeon LK is the same `eagle-fpga` LK (`version:0.5`) as Sparrow2, but its
fastboot command set is minimal: `getvar` works; `oem`, `stage`, `get_staged`
are `FAILunknown command`. `fbdownload`/`fbflash` are the only image paths;
there is no `stage`/`get_staged` RAM-dump path. `die_probe` requires
`DIE_PROBE_ALLOW_SEND=1` for `brload`/`fbgetvar`/`fboem`/`fbraw`/`fbflash`.
A modified image flash is option 3 and remains a bench plan.

### 2c. Pigeon LK is fully readable offline (2026-12-13)

`bootarea.img` is **not opaque**: it is a 0x400 head blob followed by an
`IM*H` v2 `PRAK`/`TBIE` container. The public **`TBIE-2020-02`** key unwraps it
and the public **`PRAK-2020-01`** key verifies the RSA-2048 signature. Unlike
the AP LK, there is **no efuse/inner layer**. Decrypted layout:

| Chunk | Offset | Size | Load VA |
|---|---:|---:|---:|
| `BLLK` (LK body) | `0x600` | `0x259dc` | `0xFAB80000` |
| `BLFA` | `0x25fe0` | `0x80` | `0xFABAE000` |
| `PL*I` | `0x2c000` | `0x320` | — |
| `boardinfo`/`BDIF` | `0x2d000`/`0x2d0c0` | `0x200`/`0x1b` | `0x201000` |

LK verb table at `0x257a0`: `flash:`, `erase:`, `boot` (stub, just `OKAY`),
`continue`, `reboot`, `reboot-bootloader`, `download:`, `getvar:`. There is no
`oem`, `stage`, `get_staged`, `upload`, `boot:<image>`, or `-f/-B/-T`.

**Partition gate:** `boot_verify_init` (`0xFAB87C38`) reads SE LCS; mode 0
(no RSA check, flags `0x214`, checksum only) is selected when `se_lcs_get`
fails; modes 2/1 use `0x613`/`0x713`. `flash:modem-pub_key` initialises the
verifier and loads the 0x400-byte pubkey — this is the fail-open mechanism the
public Sparrow2 work described. The runtime GPT uses the `modem-*` names in the
`flash:` dispatcher (`modem-share_info`, `-rta7_nvram`, `-rf_nvram`, `-amt`,
`-dsp_*`, `-cp`, `-package`, `-normal`, `-pub_key`, `-s1-*`, plus
`bootloader{,2}`, `flyctrl{,2}`, `m7fw{,2}`, `efuse`).

**Read-only LK next steps:** `fbgetvar`, `fbraw getvar:<product|version|serialno|kernel|all>`,
`fbdownload <small-file>` (RAM only; no `get_staged` to read it back), and
`fbraw boot|continue|reboot|reboot-bootloader`. Avoid `fbflash`, `erase:`,
`flash:*`, `fboem`, `fbupload`.

Reproduce the LK plaintext with the offline reader (it auto-detects the 0x400
wrapper):

```sh
python3 tools/pigeon/pigeon_unpack.py list bootarea.img
python3 tools/pigeon/pigeon_unpack.py extract bootarea.img   --ogs-path /path/to/dji-firmware-tools --key-name TBIE-2020-02 --out lk-out
```

**UART:** the LK log console is the **OP-TEE ramconsole**
(`optee_console_init`), not a UART. The DTB marks `uart2@f0a02000` as
`console` @921600 while the cmdline says `console=ttyS0` (uart5); host `ttyS1`
is Pigeon uart0. There is a candidate console UART outside the host's exposed
set, but no evidence the LK console is reachable on host `ttyS0/1/2/4`.

---

## 3. Firmware containers (offline, plaintext)

All three Pigeon containers are `IM*H` v2, `auth_key=PRAK` (RSA-2048 for the
Pigeon set; the Goggles 3 Sparrow2 set uses RSA-3072), `enc_key=TBIE`.

### 3.1 Chunk map

`normal.img` — the Pigeon Linux OS (25,368,768 B, header 0x140, signature 0x100,
payload 0x1831680, 4 chunks):

| Chunk | Offset | Size | Load address | Plaintext |
|---|---:|---:|---:|---|
| `TZOS` | `0x0` | `0x51b60` | `0x1f600000` | TrustZone OS (ARM) |
| `KERN` | `0x51b60` | `0x586bf8` | `0x05000000` | Linux `zImage` (ARMv7) |
| `LRFS` | `0x5d8760` | `0x12510b2` | `0x06000000` | gzip → newc cpio rootfs (38,508,800 B) |
| `LDTB` | `0x1829820` | `0x7e54` | `0x04000000` | device tree blob v17 |

`cp.img` — the SDR cores (6,015,040 B, header 0x1c0, signature 0x100, payload
0x5bc580, 8 chunks):

| Chunk | Offset | Size | Load address | What it is |
|---|---:|---:|---:|---|
| `RTOS` | `0x0` | `0x377204` | `0x10020000` | Pigeon P1 RTOS (ARM; Opus 1.3.1, linklist, frame buffers) |
| `M0IM` | `0x377220` | `0x17e0` | `0x0fffc000` | Cortex-M0 image (UART/SPI/PWM/watchdog/vsync, MPU6500) |
| `X164` | `0x378a00` | `0xf31e0` | `0x12804000` | DSP core X1643 image |
| `X450` | `0x46bbe0` | `0xca0c0` | `0x12a04000` | DSP core XC4500_0 image |
| `X451` | `0x535ca0` | `0x748a0` | `0x12c04000` | DSP core XC4500_1 image |
| `SHRI` | `0x5aa540` | `0x38` | `0xfffc2000` | shared boot info |

The three DSP images are **CEVA-X family** cores (the same ISA family as the Sparrow2
`dsp` image on N3/G3). See [`../dsp/README.md`](../dsp/README.md) for the instruction set,
vector units and tooling; our offline decoder check on `X164` is in
[`../dsp/n3-live-verification.md`](../dsp/n3-live-verification.md). The Pigeon load
addresses and a second live test on G2 remain G2-specific.
| `PHYS` | `0x5aa580` | `0x2000` | `0x0bbd6000` | PHY configuration |
| `RFNV` | `0x5ac580` | `0x10000` | `0x0bb66000` | RF NVRAM |

`info.img` — 544 B, one `SHRI` chunk at `0xfffc2000` (the `modem-share_info`
partition).

Bench image identity (SHA-256 of the pulled containers, build `10.00.81.84`):

| File | SHA-256 |
|---|---|
| `normal.img` | `15cf0d6158a18b1d4debef71c8a6e9ef2c75db8df9362225e7ff41b2e1f217c6` |
| `cp.img` | `bbe8d7d5a7dc6c3a8faf3d729d4c8c59eb208eb758d2513f28f93f5c84f21421` |
| `info.img` | `ef3fbce5c9127a0dfe6d448084b8f8cedbcbca87191d7661128c9a4389823b1c` |
| `bootarea.img` | `a6e45c65ad1308f22acd39f040f68b1c5995193fa8150dd071cce8b02f8fd4f3` |
| `/system/etc/dji.json` | `ef9344d69b425727ef95817f23b784e8b5ee7e6000189dabd4cea446c1391c31` |

Decrypted chunk hashes (for cross-checking a different unit):

| Chunk | SHA-256 |
|---|---|
| `normal_TZOS` | `27e79e83141d2f66526db0873b134bff5402f7a80f5bb650946c2ddaa82015ce` |
| `normal_KERN` | `f06fac93279b63969513d4645c47b90e8caba4a5f8b53e8685d29b5711337f5d` |
| `normal_LRFS` | `0f83c22e50e3d28ad612867263ae79e97ee4874251d8b72cc1954173e570fd6f` |
| `normal_LDTB` | `5e9a6395035151cb032850f0fc41bc6c42bc3ebd1253aeed5c4c75ff5fe76fb3` |
| `cp_RTOS` | `e2d7f538d639a2a667f490616d52036946791af5c778d174137a93109864223c` |
| `cp_M0IM` | `fae19f3ccedec42abec16c1e070851d5b68c2c62eddf95659993fed4c06d929b` |
| `cp_X164` | `b08e0adb0824a6b7a2529d589b741013ebe41305cbb26d6b61d368e2659dd628` |
| `cp_X450` | `d032e6cceba3b8125fd18a1e25ffc396bf759b6cd0f8cb4ab520bec722e90d6b` |
| `cp_X451` | `2af384be41e990920f8e61de86232766f09ea146b90de45592d984de2dee51f7` |

### 3.2 Encryption and verification

- Header: 192 B; chunk table of 32-B entries; payload begins at
  `header_size + signature_size`.
- Content key: `AES-128-ECB-decrypt(scram_key, TBIE_key)`.
- Payload: AES-128-CTR, **zero nonce, big-endian counter starting at 0**, one
  continuous stream across all chunks. Each chunk is padded to 32 B and the
  padding advances the stream. A per-chunk counter reset corrupts every chunk
  after the first — this is the detail that makes `KERN`/`LRFS`/`LDTB` readable.
- Integrity: `plain_cksum` (header +0x98) is the sum of each chunk's plaintext
  with per-chunk zero-padding. It matches 3/3 images after decryption:
  `normal.img 0x762f4fb3`, `cp.img 0x8c8a192a`, `info.img 0x001674b4`.
- The public o-gs key named **`TBIE-2020-02`** unwraps the Pigeon `scram_key`.
  The key is deliberately **not** embedded in this repository; the tool reads
  it from the o-gs table or from `--key-hex`/`PIGEON_TBIE_KEY`.
- The main Goggles 2 **AP** OTA module (`zv900_2805_v10.00.81.94...`) uses
  `UFIE`, and the public `UFIE` keys do not open it (see
  [the archive note](https://github.com/LAP87/OpenDJI-archive/blob/main/analysis/zv900-firmware-01130000.md)).
  The Pigeon sub-images are the accessible layer.

Reproduce with the new tool:

```sh
# map only, no key
python3 tools/pigeon/pigeon_unpack.py list normal.img

# decrypt + verify + extract the rootfs, using the o-gs key table
python3 tools/pigeon/pigeon_unpack.py extract normal.img \
  --ogs-path /path/to/dji-firmware-tools --key-name TBIE-2020-02 \
  --out pigeon-out --extract-cpio

python3 tools/pigeon/pigeon_unpack.py extract cp.img \
  --ogs-path /path/to/dji-firmware-tools --key-name TBIE-2020-02 \
  --out pigeon-out
```

`tools/pigeon/pigeon_unpack.py` never writes to a device and never embeds a
vendor key. Its `selftest` builds a synthetic `IM*H` v2 container and
round-trips it without vendor data.

---

## 4. Pigeon OS map

| Item | Value |
|---|---|
| Kernel | Linux `4.9.130-rt125-gcc9451ceb`, `#1 SMP PREEMPT RT`, built 2025-02-26 |
| CPU | ARMv7 Cortex-A7 (`410fc075`), 512 MB RAM (`mem=512M`) |
| Machine | `DJI Pigeon ZV900`, `compatible = "dji,pigeon"` |
| Rootfs | gzip-compressed newc cpio initramfs, 38,508,800 B, Android 6.0 userdebug |
| Build fingerprint | `pigeon/full_pigeon_zv900/pigeon_zv900:6.0/MDB08M/19109:userdebug/test-keys` |
| SELinux | enforcing (`sepolicy`, `sepolicy.dbg`) |
| `ro.debuggable` | `1` |
| `ro.secure` | `1` |
| `persist.sys.usb.config` | `rndis,mass_storage,bulk,acm,adb` |

### 4.1 Init services (`init.rc`)

| Service | Binary | Notes |
|---|---|---|
| `dji_monitor` | `dji_monitor -m` | crash/monitor service |
| `dji_sys` | `dji_sys` | system service, command agent, `sys_run_cmd`, `ac103_change_usb_debug_mode` |
| `sdrs_log` | `sdrs_log -b -e -i` | log mux to `/blackbox/sdrs_log` |
| `dji_hdvt_gnd` | `dji_hdvt_gnd -d -b -g -L` | **SDR ground service**, `SDR_AP_CMD_*` |
| `dji_wlm_slave` | `dji_wlm_slave` | Wi-Fi link manager slave |
| `dji_amt` | `dji_amt` | factory/AMT service (shell/file transfer) |
| `dji_sec` | `dji_sec` | security service |
| `start_dji_system` | `start_dji_system.sh` | starts the services, `rndis0 192.168.100.2` |
| `dji_console` | `dji_setup_uart.sh` | UART pinmux |
| `console_hb` | `console_hb.sh` | date/temperature heartbeat on `/dev/console` |
| `console` | `/system/bin/sh` | **root shell on `/dev/console`** (class main, `u:r:shell:s0`) |
| `adbd` | `/sbin/adbd` | `disabled` by default |
| `usb_bulk_raw` | `usb_bulk_raw` | `disabled`; one per interface 1–10 |

`init.pigeon.usb.configfs.rc` is the ADB switch:

```text
on property:sys.usb.config=rndis,mass_storage,bulk,acm,adb
    setprop service.adb.tcp.port 5555
    start adbd
    ... symlink ffs.adb -> configs/c.1/f6 ...
    write /sys/kernel/config/usb_gadget/g1/UDC "f0100000.usb"
```

`setup_usb.sh` decides the config:

```sh
# mpstate=0 is production
if [ $mpstate -eq 0 ] && ([ $sec_state -eq 0 ] || [ $sec_exist -ne 0 ]); then
    echo "enable usb g1 without adb"
    setprop sys.usb.config none
    setprop sys.usb.config rndis,mass_storage,bulk,acm
else
    echo "enable usb g1 with adb"
    setprop sys.usb.config none
    setprop sys.usb.config rndis,mass_storage,bulk,acm,adb
fi
```

On the bench unit the Pigeon cmdline has `mp_state=production` and no
`secure_debug=0`, so the first branch runs and ADB is off. `secure_debug=0` or
`mp_state=engineering/factory` flips it to the ADB branch. The host's boot log
confirms `enable usb g1 without adb`.

### 4.2 Useful on-device tools (in the Pigeon rootfs)

| Tool | Purpose |
|---|---|
| `modem_info.sh` | prints CP/DSP/RTA7/M0 boot state and versions from `0xFFFC1000` / NVRAM |
| `test_rf.sh` | reads CP state seq twice to prove the RF/CP is alive |
| `test_pigeon_lv_ctrl` | liveview start/stop and encryption strategy via `/dev/dmi_media_store` |
| `test_spi` | generic SPI read/write (`/dev/spidev1.1`) |
| `test_uart` | UART test |
| `usb_bulk_xfer_test_v2` | USB bulk throughput test, host/client modes, VID `2ca3` |
| `pigeon_state_pro.sh` | TPS65961 LDO + `amt_test_cmd efuse` state check |
| `duss_shell` | DUSS message/ping/capture/route-control shell |
| `dji_mb_ctrl` | DUML/DUSS message CLI |
| `wlm_share_info_dump` | Wi-Fi link manager shared info dump |
| `sdrs_log_cmd` | log mux control |

---

## 5. Hardware map (Pigeon DTB)

The decrypted `LDTB` is a valid device tree blob; `dtc -I dtb -O dts` yields
1,672 lines. The interesting map:

### 5.1 Memory / reserved regions

| Region | Address | Size | Notes |
|---|---:|---:|---|
| `modem_rsv_region@0` | `0x08000000` | `0x0b2a0000` | modem/radio reserved |
| `ion_rsv_region@0` | `0x132a0000` | `0x5000000` | ION carveout |
| `modem_rsv_region@1` | `0x182a0000` | `0x60000` | modem reserved |
| `modem_rsv_region@2` | `0x1e300000` | `0x1300000` | modem reserved |
| `trustos_rsv_region` | `0x1f600000` | `0xa00000` | TZOS |
| `modem,top_sys` | `0x60000000` | `0x800000` | top system |
| `modem,top_share` | `0xfffc1000` | `0x1000` | shared boot/status block |
| `modem,nvram_uncal_share` | `0x0b52a000` | `0x10000` | uncalibrated NVRAM |
| `modem,nvram_cal_share` | `0x0b53a000` | `0x20000` | calibrated NVRAM |

### 5.2 ICC channels (AP0 ↔ AP1 / DSP0–2 / RTA7)

The `modem` node defines the inter-core channels. The log/command channels are
the useful ones for owning:

| DMI name | ICC tx / rx | Shared memory |
|---|---|---|
| `dmi_log_x1643` | `ap0-dsp0-0.0` / `dsp0-ap0-0.0` | `0x13000000` / `0x13008000` |
| `dmi_log_xc4500_0` | `ap0-dsp1-0.0` / `dsp1-ap0-0.0` | `0x13048000` / `0x13050000` |
| `dmi_log_xc4500_1` | `ap0-dsp2-0.0` / `dsp2-ap0-0.0` | `0x13090000` / `0x13098000` |
| `dmi_log_rta7` | `ap0-ap1-0.0` / `ap1-ap0-0.0` | `0x130d8000` / `0x130f8000` |
| `dmi_msg_remote_cmd` | `ap0-ap1-1.0` / `ap1-ap0-1.0` | `0x13178000` / `0x13188000` |
| `dmi_msg_local_cmd` | `ap0-ap1-2.0` / `ap1-ap0-2.0` | `0x13198000` / `0x131a8000` |
| `dmi_msg_amt_cmd` | `ap0-ap1-3.0` / `ap1-ap0-3.0` | `0x131b8000` / `0x131c0000` |
| `dmi_data_video` | `ap1-ap0-6.0` | `0x0dbda000` |
| `dmi_data_video2` | `ap1-ap0-10.0` | `0x0dcda000` |
| `dmi_data_ip` | `ap0-ap1-5.0` / `ap1-ap0-5.0` | `0x131d8000` / `0x131e8000` |
| `dmi_data_hs` | `ap0-ap1-14.0` / `ap1-ap0-14.0` | `0x13291000` / ION |
| `dmi_media_control` | `ap0-ap1-7.0` / `ap1-ap0-7.0` | `0x13251000` |
| `dmi_liveview_store` | `ap1-ap0-10.0` | `0x3c000000` |
| `dmi_display_tx/rx` | `ap0-ap1-8.0` / `ap1-ap0-8.0` | type 2 |
| `dmi_media_video` | `ap1-ap0-11.0` | `0x35000000` |
| `dmi_fcr_cmd` | `ap0-ap1-17.0` / `ap1-ap0-17.0` | `0x13299000` / `0x1329a000` |
| `dmi_audio_tx` | `ap0-ap1-9.0` | type 2 |

### 5.3 Peripherals

| Block | Address / node | Notes |
|---|---|---|
| USB device `g1` | `f0100000.usb` (dwc3) | Pigeon gadget to the E3T host |
| USB device `g2` | `f0200000.usb` (dwc3) | second gadget |
| USB PHY | `f0a4e000.usbphy`, `f0a4f000.usbphy` | `dji_composite_phy` |
| Type-C | `tusb320` on I2C | `tusb320_i2c_init` |
| UART0 / console | `f0a05000.uart5` → `ttyS0` | Pigeon console, 921600 |
| UART1 / log | `f0a00000.uart0` → `ttyS1` | host `/dev/ttyS1` log link, 921600 |
| UART2 / UART3 | `f0a01000`, `f0a02000` | `ttyS2`, `ttyS3` |
| I2C0–9 | `f0a10000`–`f0a19000`, `f0a49000` | PMIC TPS65961 @ I2C0 `0x48` |
| SPI0–5 | `f0a0b000`–`f0a0f000`, `f0a1d000` | `test_spi` uses `/dev/spidev1.1` |
| RF temperature | `f0a71000.omc/voltage6`, `voltage7` | `rf_temp`, `rf_temp_2` in `dji.json` |
| PMIC LDO | `i2c0/0-0048/...on_off_ldo/state` | `pigeon_state_pro.sh` writes `6 1` / `6 0` |

### 5.4 Shared boot/status block (`modem_info.sh`)

The Pigeon `modem_info.sh` is a ready-made map of the AP↔CP shared state. The
host can read these addresses only through the SDR debug path, but they are the
canonical field list:

| Field | Address | Notes |
|---|---:|---|
| `boot_status_apa7` | `0xFFFC1000` | AP0 boot status |
| `boot_status_rta7` | `0xFFFC1004` | RTA7 boot status |
| `boot_status_m0` | `0xFFFC1008` | M0 boot status |
| `boot_status_x1643` | `0xFFFC100C` | DSP0 boot status |
| `boot_status_4500_0` | `0xFFFC1010` | DSP1 boot status |
| `boot_status_4500_1` | `0xFFFC1014` | DSP2 boot status |
| `dsp_build_date/time` | `0xFFFC1070` / `0xFFFC107C` | DSP build info |
| `cpa7_build_date/time` | `0xFFFC1088` / `0xFFFC1094` | CP build info |
| `dbg_cp_ready` | `0xFFFC1117` | CP ready flag |
| `cp_state` | `0xFFFC111C` | CP state byte |
| `cp_report` / `cp_report_seq` | `0xFFFC111D` / `0xFFFC111E` | report/seq |
| `cp_boot_status0/1` | `0xFFFC1120` / `0xFFFC1124` | CP boot status |
| `uav_or_gnd` | `0xFFFC1130` | role |
| `cpa7_version*` | `0xFFFC1188`–`0xFFFC118B` | CP version |
| `dsp_version*` | `0xFFFC1190`–`0xFFFC1193` | DSP version |
| `nvram_uncal_base` | `0x0B52A000` | gnd_id `+0x04`, uav_id `+0x0C`, run_time `+0x18` |
| `dsp_assert_info` | `0x118FF000` | DSP assert record |
| `mcore_sys_tick` | `0xFFFB3070` | M0 tick |
| `mcore_canspi_rxb/txb` | `0xFFFB307C` / `0xFFFB3080` | M0 CAN/SPI |
| `mcore_built_*` | `0xFFFB3084`–`0xFFFB308B` | M0 build date/time |

---

## 6. The SDR control surface (`dji_hdvt_gnd`)

`dji_hdvt_gnd` is the ground-side SDR service on the Pigeon. Its strings expose
both a high-level control API and a low-level debug path:

### 6.1 Low-level debug (the "owning" primitive)

```text
hdvt_sdr_debug_read:  processor_source %d, data_type %d, address 0x%x
hdvt_sdr_debug_write: processor_source %d, data_type %d, address 0x%x, value 0x%x
hdvt_send_cmd_to_cp: SDR_AP_CMD_SDR_DEBUG_READ failed
hdvt_send_cmd_to_cp: SDR_AP_CMD_SDR_DEBUG_WRITE failed
```

This is a **core-agnostic read/write**: choose the processor source (AP0/AP1/
DSP0–2/RTA7/M0), a data type/width, an address, and a value. It is the intended
path to read the SDR core memory and to poke the RF/PHY registers without
re-flashing anything.

### 6.2 High-level SDR commands

| Command family | What it controls |
|---|---|
| `SDR_AP_CMD_REQ_FREQ_ENERGY` | frequency energy / scan |
| `SDR_AP_CMD_REQ_SDR_RT_STATUS` | real-time SDR status |
| `SDR_AP_CMD_SET_RF_CERT_CONFIG` | RF certification/regulatory config |
| `SDR_AP_CMD_SET_SDR_SILENT` | RF silent mode |
| `SDR_AP_CMD_SEARCH_REQ` / `SDR_AP_CMD_SELECT_UAV_REQ` | scan / select air unit |
| `SDR_AP_CMD_SET_ANALOG_MODE` | analog mode |
| `SDR_AP_CMD_RM_COUNTRY_CODE_GET/SET_REQ` | country code |
| `SDR_AP_CMD_SDR_FACTORY_REQ` | factory mode |
| `SDR_AP_CMD_SET_VT_CONFIG_INFO` / `SDR_AP_CMD_WATCH_MODE_QUERY` | VT config/watch mode |
| `SDR_AP_CMD_CHANNEL_TEST_REQ` | channel test |
| `SDR_AP_CMD_MAC_PARAM_GET_REQ` / `SDR_AP_CMD_PHY_PARAM_GET_REQ` | MAC/PHY parameters |
| `SDR_AP_CMD_DFS_CAC_REP_IND` | DFS CAC |
| `SDR_AP_CMD_MU_FPV_CONFIG_REQ` | MU/FPV config |
| `SDR_AP_CMD_PUSH_FC_OSD` / `SDR_AP_CMD_PUSH_GPS_INFO` | OSD/GPS push |
| `SDR_AP_CMD_RELAY_FREQ_PEER_START` / `SDR_AP_CMD_RELAY_FUNC_SWITCH` | relay/peer |
| `SDR_AP_CMD_REQ_SDR_LOG` | SDR log pull |
| `SDR_AP_CMD_SIGNAL_STRENGTH_CONFIG` | signal strength config |
| `SDR_AP_CMD_PEER_CANCEL` | cancel pairing |

The exact `SDR_AP_CMD_*` set/id table, the `0xFEEDFACE` hdvt frame and the
`hdvt_sdr_debug_read/write` payload layouts are in
[`pigeon-sdr-command-map.md`](pigeon-sdr-command-map.md). The debug read is
**set 3 / id `0x06`**; the write is **set 3 / id `0x07`**.

Service-level helpers: `hdvt_sdrs_reconfig_sdr`, `hdvt_sdrs_rf_silent`,
`hdvt_sdrs_start_pairing`, `hdvt_sdrs_reboot`, `hdvt_sdrs_nvram_sync`,
`hdvt_sdrs_ctrl_get_cp_state`, `hdvt_sdrs_ctrl_set_state`,
`hdvt_sdrs_heart_beat_handler`, `hdvt_sdrs_heartbeat_watchdog_entry`.
Glass-side handlers: `hg_hdvt_glass_set_antenna_analog_handler`,
`hg_hdvt_sdr_amt_process`, `hg_hdvt_sdr_scan_freq_req`,
`hg_hdvt_select_channel_request`, `hg_hdvt_set_sdr_role_mode`,
`hg_hdvt_glass_set_sdr_silent_handler`, `hg_hdvt_racing_phy_check_req`,
`hg_hdvt_relay_freq_peer_req`, `hg_hdvt_req_freq_energy`,
`hg_hdvt_sdr_get_lbt_status`, `hg_hdvt_sdr_set_lbt_status`,
`hg_hdvt_sdr_link_req`, `hg_hdvt_sdr_revert_role`.

### 6.3 Message transport and host IDs

| Item | Value |
|---|---|
| Host `machine_id` | `0x900` (host `platform` in `/system/etc/dji.json`) |
| Pigeon system service | `vt_gnd` **host 0x0e, index 1** (`0xe1`) |
| Host `sdrs_agent` route table | `host=vt_gnd`, `index=4`; `e1: vt_gnd idx=1` is enabled |
| Host `test/diag` route table | `host=test`, `index=7`; `e0/e4/e6/e7` enabled |
| Host tools | `/system/bin/duss_shell`, `/system/bin/dji_mb_ctrl` |
| Pigeon tools | `/system/bin/duss_shell`, `/system/bin/dji_mb_ctrl`, `/system/bin/dji_amt` |

`duss_shell` can `ping`, `msg_send` (`cmd_set`/`cmd_id`/`data`), `capture`,
`route_control`, `log`, `dump` and `stat`.

**Live attempt (2026-12-12) — the route is present but the `su:s0` client cannot
use it.** `dji_mb_ctrl` parses `-g` with `atoi`, not `strtoul` with base 0: the
literal `-g 0x0e` is read as **0**, which is why the first attempts sent to
`0x0100`. The working spelling is decimal:

```sh
dji_mb_ctrl -S sdrs_agent_service -R sdrs_agent -m 0x900 -g 14   -s 0 -c 1 -o 1500
# Send message, from machine 0x900 host 0e04, to machine 0x900 host 0e00
# duss_event_send_sync_v2() error: -1007
```

`-g 14` correctly targets `vt_gnd` index 0 (`0x0e00`), which is the Pigeon's
`dji_hdvt_gnd`/system-service side. The `sdrs_agent` route table in `dji.json`
does contain `e0: vt_gnd idx=0` (`local: glass/1`), but the standalone
`dji_mb_ctrl`/`duss_shell` client cannot use the running agent's channel: every
variant returned `-1007` (`duss_event_send_sync_v2`), and `duss_shell` with
`test/diag` initialises but fails the vector lookup for every target
(`0900:1c01`, `0900:00e0`, `0900:00e4`, `0901:00e0`, ...):
`Can't find route table vector when find route item`. This is the same
LSM/service-domain boundary the G3 track hit: the route table and its shm
belong to the running `dji_sdrs_agent`/`dji_sys` domain, not to `u:r:su:s0`.
The next step is therefore a **service-domain exec** (the `dji_blackbox`
`19/31` sink or a `sys_perf` hook), not another route-table config.

`dji_amt` is the highest-value Pigeon-side surface: the AMT `task_start`
payload can carry an arbitrary `cmdstr` at `+0x222`; it is copied and run by
`popen(cmdstr)` as root (`0x2d76`), streams the output, and accepts
CRC32-checked files + `chmod`. Endpoint `amt_service.AMT` = `vt_gnd/2`.
Preconditions: ENG/factory state or `androidboot.secure_debug=1`, a one-time
auth blob, a non-zero timeout and in-bounds lengths; there is no cmdstr
whitelist. The host `dji_amt` does **not** forward an arbitrary `cmdstr`; the
Pigeon AMT service is addressed independently. This is static/inferred, not
live; see [`pigeon-sdr-command-map.md`](pigeon-sdr-command-map.md) §6.3.

---

## 7. Owning paths

### A. Offline (done)

Decrypt `normal.img` and `cp.img`, extract the rootfs, and analyze the SDR
firmware. This is complete for the current `10.00.81.84` Pigeon set and is
reproducible with `tools/pigeon/pigeon_unpack.py`. It yields the kernel, DTB,
init scripts, service binaries, RTOS, M0 and DSP images, and the RF/PHY NVRAM.

### B. Live SDR read/write (recommended next step)

Use `dji_hdvt_gnd`'s `SDR_AP_CMD_SDR_DEBUG_READ/WRITE` to read the Pigeon's
shared status block (`0xFFFC1000`), then the SDR core memory. The command is
addressed to `vt_gnd` `0x0e/1` over the host's `sdrs_agent` route table. This
is read/write to the *running* radio, so start read-only (`processor_source`,
`data_type`, `address`) and only write to known-safe registers. The Pigeon's
`modem_info.sh` gives the first addresses to validate.

### C. Enable ADB on the Pigeon

The Pigeon's `adbd` is only started when `sys.usb.config` contains `adb`.
`init.pigeon.usb.configfs.rc` then sets `service.adb.tcp.port 5555` and starts
`adbd`; the Pigeon's `rndis0` is `192.168.100.2`. To enable it:

1. Get a command-execution primitive on the Pigeon (the `dji_sys`
   `sys_run_cmd` / `api_ask_table_or_excute_cmd` path, the `dji_amt` factory
   path, or the modified-rootfs path below).
2. `setprop sys.usb.config none`
   `setprop sys.usb.config rndis,mass_storage,bulk,acm,adb`
3. Bring up the host RNDIS interface to the Pigeon and
   `adb connect 192.168.100.2:5555`. On the bench host `usb0` is down and the
   Pigeon RNDIS interfaces have no kernel driver bound while `dji_sdrs_agent`
   holds them through `usbfs`; stop the agent (or unbind/re-bind `rndis_host`)
   after the Pigeon has ADB enabled. **Live check:** stopping the agent does
   bind `rndis_host` to `2-1:1.0/1.1`, but `usb0` stays `DOWN` with no carrier
   even after `ip link set usb0 up` + `192.168.100.1/24`; the Pigeon-side
   RNDIS link did not come up. The RNDIS path is therefore not a shell by
   itself, and ADB is still off on the Pigeon.

The `ac103_change_usb_debug_mode` function in `dji_sys` is the stock USB mode
switch (`fcn.00049500` in the Pigeon binary: `usb1 control state to host`,
`usb0 control idle to device`, `ac103 listen usb`). It is likely the same path
the goggles UI uses for "USB debug"; its DUSS cmd_set/cmd_id is not extracted
yet.

### D. Modified `normal.img` via LK (bench plan)

The public Sparrow2 work (`ggurov/dji-goggles3-display-unit`
`MODEM_LOAD_CHAIN.md`) established that the LK partition gate is **fail-open**
when `modem-pub_key` is not flashed in the same session: unsigned/signature-
zeroed `cp.img` loads OKAY until the pubkey is flashed. The Pigeon LK is now
fully readable offline (§2c): `TBIE-2020-02` + `PRAK-2020-01`, no inner layer,
`boot_verify_init` mode 0 = checksum-only when `se_lcs_get` fails, and
`flash:modem-pub_key` initialises the verifier. If the Pigeon LK behaves the
same, a patched `normal.img` can be flashed without the PRAK private key:

1. Patch the `LRFS` cpio (e.g. force `setup_usb.sh` to the ADB branch, or add a
   startup script that starts a shell/ADB).
2. Rebuild the `IM*H` v2 container: recompute `encr_cksum` (keyless) and
   `plain_cksum` (we know the plaintext), and re-encrypt with the content key
   (or generate a new content key and wrap it with `TBIE-2020-02`).
3. Reset to BootROM, `brload bootarea.img`, and `fastboot flash modem-normal
   normal_patched.img` **without** flashing `modem-pub_key`.
4. Recover by re-flashing the stock `normal.img` (we have it) or by
   power-cycling; the bootarea/LK is untouched.

This is the most reliable "own the OS" path, but it is a radio-flash operation:
back up `/vendor/modem_firmware/pigeon/*` and `/cali/sdr/*` first, and do not
flash `modem-pub_key` or any OTP/efuse. The Pigeon's `normal.img` is a ramdisk,
so a bad patch does not touch the host's `/system`.

### E. UART console (not wired to the host)

The Pigeon's `service console /system/bin/sh` is on `/dev/console` = `ttyS0`.
The host's `/dev/ttyS1` is the Pigeon's `ttyS1` log UART, not the console.
Writing `id` to host `ttyS1`/`ttyS0`/`ttyS2`/`ttyS4` produced no shell output on
the bench. If a board revision wires `ttyS0` to the host, the console is a root
shell (`u:r:shell:s0`); otherwise use B/C/D.

### F. Host service-domain exec — current status (2026-12-13)

| Surface | Verdict |
|---|---|
| `sys_perf` filename hook | **dead** on `10.00.81.84` (all five dirs, four hooks each, 10 MiB trigger, reboot; no marker/output) |
| `dji_blackbox` `19/31` | **not exploitable**: `bb_event_cb_log_export_ext` exists, but the `busybox df \| grep %s` template is absent; the 19/31 client input is one byte; no whitelist but no injection. The N3 0900 RCE is not reproducible. |
| `dji_sys` `0x54/0x30` md-upgrade | **absent** on ZV900; `sys_platform_zv900_post_init` registers only `(3,0x43)` FC-OSD |
| `dji_amt` `popen(cmdstr)` | real root exec, but requires ENG/factory or `secure_debug=1`, a one-time auth blob, and `vt_gnd/2` access (service-domain boundary) |
| residual `dji_blackbox` second-order | **real data flow, gated off on the AP**: `log_expo_generate_todo_list` interpolates `/blackbox/info/*.json` path strings into `busybox tar -cf - %s \| pv \| pigz` via `sh -c`. But the AP `dji.json` has **no `log_export`** (0 hits; `tools` is only `log_alignment`), so `bb_log_export_init` never runs and `0x00/0xEB` returns `0xFF`. The Pigeon `dji.json` has **9 `log_export` entries**, so the sink is **latent on the die**. Trigger: `0x00/0xEA` payload `01` (start) then `0x00/0xEB` (mode 1); the injected path must pass `stat()`, so put the command in a directory name. Reaching the Pigeon `blackbox/2` still needs DUSS/service-domain access. |

---

## 8. External context and related repositories

**Public access summary (2026-12-12):** the public Goggles 2 record stops at
root ADB (`Twotoz/GxVRX`, `unRealityWorks/OpenG2`); `2ca3:5002` / Pigeon is not
publicly documented; the DUSS gate is documented for N3/G3 (`ggurov`,
`E420Z`, `tinkerglass`); `-1007` is a service-domain/label failure, not a route
syntax error. The best ZV900-specific doc is `unRealityWorks/OpenG2` (root
carried to V01.14 via an official update; `start_dji_system.sh` →
`test_usb_property.sh 1` → `sys.usb.config=uvc,bulk,adb` → PID `0x0021`).
`setprop dji.*` is the documented way to make init restart DJI services as
root; the root shell still cannot change the USB config or write the gadget.
`07/64` engpc is confirmed dead on ZV900 (`dji_network 0.00.09.29`); `28/5`
serves identity XML via `00/4F`; `29/2` answers only from `10/0`; `gpio0` is
publicly corroborated as the radio-chip reset, and `burn_otp_pigeon_0.sh`
exists in `/system/bin` (never run it).

| Source | What it contributes |
|---|---|
| [`o-gs/dji-firmware-tools`](https://github.com/o-gs/dji-firmware-tools) | `dji_imah_fwsig.py`: `IM*H` v1/v2 parser, per-image `scramble_key` unwrap, AES-CTR single-stream v2 semantics, the public `TBIE-*`/`UFIE-*`/`PRAK-*` key tables. The `TBIE-2020-02` entry opens the Pigeon set. |
| [`ggurov/dji-goggles3-display-unit` — `MODEM_LOAD_CHAIN.md`](https://github.com/ggurov/dji-goggles3-display-unit/blob/main/MODEM_LOAD_CHAIN.md) | The closest public hardware/firmware map for the sibling Sparrow2 die: `2ca3:0040` → `18d1:d00d` state machine, `gpio0` reset, the twelve `etc/s2_fastboot.json` partitions, the fail-open partition gate, and the note that **G2 pigeon images are 256-byte RSA-2048**. |
| [`LAP87/OpenDJI-archive` — `analysis/zv900-firmware-01130000.md`](https://github.com/LAP87/OpenDJI-archive/blob/main/analysis/zv900-firmware-01130000.md) | Goggles 2 OTA 01.13.0000, module `zv900_2805_v10.00.81.94`, `UFIE`, no public key: the main AP module is not offline-readable. It fixes the Pigeon sub-images as the accessible layer. |
| [`Twotoz/GxVRX`](https://github.com/Twotoz/GxVRX) | The public Goggles 2 root vector (SSID shell injection, `/data/enable_uvc` marker, version gate). The bench ZV900 root used this path; see [`zv900-goggles2-recon.md`](../root-and-security/zv900-goggles2-recon.md). |
| [`unRealityWorks/OpenG2`](https://github.com/unRealityWorks/OpenG2) | ZV900-only; root on V01.05 and carried to V01.14 via official update; boot chain `start_dji_system.sh` → `test_usb_property.sh 1` → `sys.usb.config=uvc,bulk,adb` → PID `0x0021`; `host/duml/*` is derived from OpenDJI `c140dbf`; explicit root-shell limits (no USB-config change, no gadget write), `setprop dji.*` service restarts, `28/5` identity XML via `00/4F`, `29/2` only from `10/0`; no DUSS/Pigeon path. |
| [`E420Z/DJI-GOGGLE-N3-ADB-ROOT-SHELL-APP`](https://github.com/E420Z/DJI-GOGGLE-N3-ADB-ROOT-SHELL-APP) | `dji_blackbox` `19/31` RCE wire format and the SELinux reason it is a root shell (`dji_services` may exec `/system/bin/sh`; `dji_amt`/`dji_wlm` may not). N3 fw 0900. |
| [`fpv-wtf/wtfos`](https://github.com/fpv-wtf/wtfos) | Older DJI FPV Goggles/Air Unit firmware modification framework; per-device `pigeon_wm150*.env`/`pigeon_wm170_gls.env`, `WTFOS_SELINUX_DISABLE` values (address mapping unverified for ZV900). |
| [`tinkerglass-org/tinkerglass`](https://github.com/tinkerglass-org/tinkerglass), [`morrob955/OpenGoggles`](https://github.com/morrob955/OpenGoggles) | Goggles 3 mod platforms (Sparrow2 generation); `duss.h`/`mcu_duss.c` document the host `(type<<8)|index` addressing and the "two clients → `-1007`" rule. Adjacent, not ZV900. |
| [`AndriiShramko/shramko-goggles-link`](https://github.com/AndriiShramko/shramko-goggles-link), [`fpvout/DigiView-Android`](https://github.com/fpvout/DigiView-Android) | Goggles 2 USB video out; display/transport context, not SDR. |

The repository's own prior work is the other half of the map:
[`zv900-goggles2-recon.md`](../root-and-security/zv900-goggles2-recon.md),
[`sparrow2-architecture.md`](sparrow2-architecture.md),
[`sparrow2-container-encryption.md`](sparrow2-container-encryption.md),
[`crypto-and-containers.md`](../root-and-security/crypto-and-containers.md).

---

## 9. Safety and open items

**Safety:** receive-only RF; no TXDFE/TX-release writes; no OTP/efuse/RPMB; no
`/system` writes; back up `/vendor/modem_firmware/pigeon` and `/cali/sdr`
before any Pigeon flash. A Pigeon flash is a radio-flash operation, not an
Android `/system` change; the host bootchain and the goggles UI are separate.

**Open items (in order):**

1. Run the DUSS client from a service domain (the `su:s0` client is blocked
   with `-1007`; see §6.3), then send a read-only
   `SDR_AP_CMD_REQ_SDR_RT_STATUS` / `SDR_AP_CMD_SDR_DEBUG_READ` to `vt_gnd`
   `0x0e/0` or `0x0e/1`; validate against `modem_info.sh` (`0xFFFC1000`).
2. Extract the exact DUSS `cmd_set`/`cmd_id` for `SDR_AP_CMD_SDR_DEBUG_READ/
   WRITE`, `SDR_AP_CMD_SET_ANALOG_MODE`, `SDR_AP_CMD_SEARCH_REQ`,
   `SDR_AP_CMD_SELECT_UAV_REQ` and `ac103_change_usb_debug_mode` from the
   Pigeon `dji_sys`/`dji_hdvt_gnd` binaries.
3. Open a Pigeon shell: `sys_run_cmd`/`api_ask_table_or_excute_cmd`, the
   `dji_amt` factory path, or the modified `normal.img` bench plan. The host
   DUSS path to the Pigeon is blocked from `su:s0`; a service-domain exec is
   the prerequisite for option C.
4. Enable ADB (`sys.usb.config` + `adb`), bring up the host RNDIS peer, and
   confirm `adb connect 192.168.100.2:5555`.
5. Map the live SDR registers: use the decrypted `RTOS`/`X164`/`X450`/`X451`
   strings and the `PHYS`/`RFNV` blobs to pick safe read addresses; do not write
   TX/PA/OTP.
6. If the Pigeon LK accepts a re-encrypted `normal.img` without `modem-pub_key`,
   document the exact gate and add a `pigeon_rescue.py` recovery path.
7. The N3 `0x54/0x30` md-upgrade sink is **absent** on ZV900: `host_dji_sys`
   has no `md_upgrade` strings, no `(0x54,0x30)` registration, and
   `sys_platform_zv900_post_init` registers only `(3,0x43)` FC-OSD. That path is
   dead here; do not spend time on it.

---

## 10. Reproduction quick reference

```sh
# 1. Identity (read-only)
adb shell 'cat /sys/bus/usb/devices/2-1/idVendor /sys/bus/usb/devices/2-1/idProduct'
# 2ca3
# 5002

# 2. Pull the Pigeon firmware set (read-only)
adb pull /vendor/modem_firmware/pigeon/normal.img
adb pull /vendor/modem_firmware/pigeon/cp.img
adb pull /vendor/modem_firmware/pigeon/info.img
adb pull /vendor/modem_firmware/pigeon/bootarea.img
adb pull /system/etc/dji.json

# 3. Map + decrypt + extract
python3 tools/pigeon/pigeon_unpack.py list normal.img
python3 tools/pigeon/pigeon_unpack.py extract normal.img \
  --ogs-path /path/to/dji-firmware-tools --key-name TBIE-2020-02 \
  --out pigeon-out --extract-cpio

# 4. Device tree
dtc -I dtb -O dts -o pigeon.dts pigeon-out/normal_LDTB.bin

# 5. Pigeon boot log (host side, read-only)
adb pull /blackbox/sdrs_log/serial_log/UART64.log
grep -E 'Machine model|Linux version|Kernel command line|ttyS|dwc3|icc' UART64.log
```

---

## Appendix A — Live attempt log (2026-12-12)

Host `e3t_zv900`, fw `10.00.81.84`, root `u:r:su:s0`. Every command below is
read-only; the agent was restored to `dji.sdrs_agent_service=1` after each
test and the Pigeon stayed on `2ca3:5002`.

**A.1 DUSS target discovery.** `dji_mb_ctrl` parses `-g` with `atoi`, so
`-g 0x0e` becomes 0 and targets `0x0100`. Decimal `14` targets `0x0e00`:

```text
$ dji_mb_ctrl -S sdrs_agent_service -R sdrs_agent -m 0x900 -g 14 \
    -s 0 -c 1 -o 1500
Send message, from machine 0x900 host 0e04, to machine 0x900 host 0e00,
  msg_id: 00000001, attrib: 00000040, len: 0, data:
duss_event_send_sync_v2() error: -1007
operation fail, error: -1007
```

`duss_shell` with `test/diag` initialises (`Create route item 0x8:0x1`) but
fails the vector lookup for every target:

```text
$ duss_shell config 0 0x900 0x1c01 test diag
$ duss_shell msg_send host_id=0x1c01 cmd_set=0 cmd_id=0x89 s r data=64756d70
init:167:init ok
Can't find route table vector when find route item 0900:1c01
main:176:connector execute fail, ret=duss route error
```

Same for `0900:00e0`, `0900:00e4`, `0900:1e07`, `0901:00e0`. The route table
entries exist in `dji.json`; the `su:s0` client cannot use the running
agent's channel.

The Pigeon `dji_amt` route is blocked the same way. The host `amt_service` /
`AMT` table (local `glass/2`) has `e2: vt_gnd idx=2 local=glass/1`, but:

```text
$ duss_shell config 0 0x900 0xe2 amt_service AMT
Create route item 0xe:0x2's channel result=-1001
Bind socket fail! ret = -1, errno = 98
Can't find route table vector when find route item 0900:00e2
```

`errno 98` is `EADDRINUSE`: the running `dji_amt` owns the socket. Reaching the
Pigeon `dji_amt` `popen(cmdstr)` endpoint therefore also needs a service-domain
exec (or a Pigeon-side primitive), not another route-table config.

**A.2 Pigeon RNDIS.** With the agent stopped, the kernel binds `rndis_host`:

```text
2-1:1.0 driver: .../rndis_host
2-1:1.1 driver: .../rndis_host
usb0: <BROADCAST,MULTICAST> mtu 1500 state DOWN
      link/ether d2:7d:e6:d9:00:88
carrier= (empty)
```

`ip link set usb0 up` + `ip addr replace 192.168.100.1/24 dev usb0` leaves
`usb0` `DOWN` with no carrier; `ping 192.168.100.2` returns `Network is
unreachable`. The Pigeon-side RNDIS link did not come up.

**A.3 UART.** Writing `id` to host `ttyS1` (Pigeon `ttyS1` log link) and to
`ttyS0`/`ttyS2`/`ttyS4` produced no shell output. The Pigeon console shell is
on its own `ttyS0`, not on the host's UARTs.

**A.4 `sys_perf` hook is dead on this ZV900 build.** The N3/G3 filename
injection (`ktop.log.9999901;x=${PATH:0:1};sh ${x}data${x}dji${x}...`) was armed
in all five `/blackbox/system/sys_perf/{0..4}` dirs, four hooks per dir, with a
direct marker (`/data/dji/odji_hook_ran`) and a probe script that writes
`/data/dji/odji_svc_probe.txt`. The `sys_perf_log` service was restarted, a
10 MiB `ktop.log.9999999` was written to the active dir, and the unit was
rebooted. **No marker and no probe output appeared.** The public N3/G3 hook does
not fire on `10.00.81.84`; do not rely on it here.

**A.5 LK bringup is live.** The volatile path in §2b worked twice: BootROM
`2ca3:0040` → `die_probe brload` → LK `18d1:d00d` → `fbgetvar` `eagle-fpga`
`version:0.5`; recovery by the running agent's `gpio0` re-run returned the die
to `2ca3:5002` in ~10 s. This is the current best "own the SDR die" primitive;
it does not need a service-domain exec.

**A.6 Conclusion.** Option 1 (DUSS read-only) is still gated by the host's
service-domain/LSM boundary (`-1007`), and option 2 (Pigeon ADB) needs a Pigeon
command primitive. The LK bringup (§2b) is the working bootloader-level path;
the next steps are `fbgetvar`/`fboem` mapping (read-only), then either a
service-domain exec for `SDR_AP_CMD_SDR_DEBUG_READ` or the Pigeon `dji_amt`
`popen` endpoint (`vt_gnd/2`). A modified image flash remains option 3 and is
not part of this run.

---

---

## 10. Live-Verified Volatile SDR & Route C `VIDEO0` Pipeline (2026-12-13..14)

- **Reproducible image patching & volatile LK boot:** `tools/pigeon/pigeon_patch_analog.py` + `pigeon_repack.py` + `sdr/pigeon_bringup.py --keepalive` boot `normal_adb_plain.img` (Pigeon iface 6 `ff/42/01` ADB), `cp_analog_plain.img` (`RTOS` hook at `0x10230c00` via `bl` at `0x0586ac`, widened 5.8 GHz Band 4 `0x08ec..0x0adf` `5470.0–5969.0 MHz`), and `info_plain.img` with `modem-pub_key` omitted (LK mode 0). `--restore` + `setprop dji.glasses_service 1` returns 100% to stock (`ff/43/01`).
- **RXDFE capture & RTA7 watchdog boundary:** Chain 0 DMA ping-pong sits at `0xFAD40000` (`0x2D000` B = 46,080 IQ16 samples = 3.0 ms @ 15.36 MSPS; Chain 1 at `0xFAD9A000`). Blocking `rta7_hook_body()` for >3 s in `CMD_STREAM` trips the CP heartbeat watchdog; bounded `CMD_STREAM` chunks (`44..200` halves = `66..300 ms`) run indefinitely with zero resets and `ovr=0`. A 4-tier 5-instruction `ubfx` auto-shifter (`0/2/4/6`) keeps copy time `<0.9 ms` per 1.5 ms half while preserving dynamic range on weak VTXs (`±48` `IQ16` at `sh=0`).
- **On-die `FM_S8` + async USB 3.0 `bulk10` + `VIDEO0`:** `pigeon_iq_tx.c` converts IQ8 via a `2×`-unrolled `clz`-normalized 16 KiB L1-LUT and batches 92,160 B writes to `/dev/usb-ffs/bulk10/ep2`. Host `pigeon_sdr_daemon.c` drains `ep 0x8b` via 16×15,360 B async URBs (`20 ms` gap reset), writes `sdr-canvas.shm`, and `mod_g2_video0.so` acquires `VIDEO0` (`plane_id=4`, `ARGB8_I32=20014`, `1920×1080`) cleanly under stock `GRAP0` OSD.
- **Runtime `CMD_SET_NF` finding:** `safe_write16_asm` (temporary `DACR=0xFFFFFFFF` + local `VBAR` Data Abort trap) writes all 89 `RTOS` + 43 `X164` DDR slots with `faults=0` and zero crashes, but live 5804 vs 5826 MHz RF testing confirmed CEVA `X164` caches its tuned channel in private TCM after boot — channel changes require `pigeon_patch_analog.py --freq <MHz>` + LK reload.

---

*Bench unit: `e3t_zv900`, fw build `10.00.81.84`, rooted via the GxVRX SSID
vector. The live USB, `dji.json`, boot log and image pull are from this unit;
the plaintext maps are offline from the pulled images. Nothing in this document
writes flash or transmits RF.*
