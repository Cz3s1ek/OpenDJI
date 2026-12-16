/*
 * s2_ap_hook.c — Volatile Sparrow2 AP Cortex-M7 SDR hook for DJI Goggles N3 (fw 01.00.0900).
 *
 * Installed strictly in volatile AP ITCM at 0x00051000 (MPU R0 RX) by patching 1 word
 * in AP's do_system_init table (0x00000890: omc_init 0x00028781 -> 0x00051001).
 * Writable .bss lives at 0x61180000 (former LK SRAM, already RW in stock AP MPU R4).
 *
 * Programs unused MPU region R12 to map 0x73000000..0x733fffff (4 MiB SHARERAM/HARQRAM)
 * full RW so AP can directly read the I/Q DMA buffers (streaming ring at 0x73340000, the
 * one-shot capture ring at 0x731d8000) and shminfo at 0x731b6850.
 *
 * Incorporates adv25 static verification findings F1-F6:
 *  - F1: reads live dump engine base pointer from L1C DTCM *(0x71201ddc) (fallback 0x50020000)
 *  - F2/F3: uses verified stock clock/reset sequence (base+0x34=1, 0x4000504c..0xb4=0x40060)
 *           and stock Mode A default cfg=0x00130001 (bit8=0)
 *  - F4: bounds CMD_BENCH_TX reads strictly within 0x1e8000 (no OOB past I/Q buffer)
 *  - F5: opens usb0bulk10 cleanly with stock pool settings (zero unverified struct pokes)
 *  - F6: receive-only write guard blocks TXDFE (0x52080000..0x5209ffff) and CP/TX release regs
 *  - F7: on-AP FM-S8 discriminator (CMD_IQ_DEMOD_S8) streams phase bytes; 127 codes == pi rad
 */

#include <stdint.h>
#include <stddef.h>
#include "fm_s8_ap.h"
#include "search_hold_proto.h"
#include "fm_fe_m7.h"
#include "fm_sync_detect.h"
#include "iq_wrap.h"
#define CMD_IQ_CAPTURE_ALIGN 20u

typedef int      (*omc_init_fn)(void);
typedef void     (*ap_log_fn)(int level, const char *fmt, ...);
typedef int      (*kal_task_create_fn)(void **handle, const void *attr);
typedef void     (*vtask_delay_fn)(uint32_t ticks);
typedef uint32_t (*xtask_tick_fn)(void);
typedef void    *(*dev_find_name_fn)(const char *name);
typedef void    *(*dev_open_id_fn)(uint32_t dev_id, uint16_t flags);
typedef int      (*dev_read_fn)(void *dev, uint32_t off, void *buf, uint32_t len);
typedef int      (*dev_write_fn)(void *dev, uint32_t off, const void *buf, uint32_t len);

#if defined(TARGET_G3_WM1695)
/* ---- Verified G3 wm1695 (e3t_zv902, fw 01.00.1600) AP Thumb-2 symbols (bit0 = 1) ---- */
#define STOCK_OMC_INIT   ((omc_init_fn)0x00027a21u)
#define AP_LOG           ((ap_log_fn)0x000058d5u)
#define KAL_TASK_CREATE  ((kal_task_create_fn)0x00022aa1u)
#define VTASK_DELAY      ((vtask_delay_fn)0x00038341u)
#define XTASK_GET_TICK   ((xtask_tick_fn)0x0003c2c9u)
#define DEV_FIND_NAME    ((dev_find_name_fn)0x0000f919u)
#define DEV_OPEN_ID      ((dev_open_id_fn)0x0000f975u)
#define DEV_READ         ((dev_read_fn)0x0000f9a1u)
#define DEV_WRITE        ((dev_write_fn)0x0000fa2du)
#elif defined(TARGET_G3_1400)
/* ---- Verified G3 (e3t_zv902, fw 01.00.1400) AP Thumb-2 symbols (bit0 = 1) ---- */
#define STOCK_OMC_INIT   ((omc_init_fn)0x0000a625u)
#define AP_LOG           ((ap_log_fn)0x00006409u)
#define KAL_TASK_CREATE  ((kal_task_create_fn)0x0001e3d1u)
#define VTASK_DELAY      ((vtask_delay_fn)0x00031809u)
#define XTASK_GET_TICK   ((xtask_tick_fn)0x000350edu)
#define DEV_FIND_NAME    ((dev_find_name_fn)0x0000e311u)
#define DEV_OPEN_ID      ((dev_open_id_fn)0x0000e36du)
#define DEV_READ         ((dev_read_fn)0x0000e399u)
#define DEV_WRITE        ((dev_write_fn)0x0000e425u)
#else
/* ---- Verified N3 01.00.0900 AP Thumb-2 symbols (bit0 = 1) ---- */
#define STOCK_OMC_INIT   ((omc_init_fn)0x00028781u)
#define AP_LOG           ((ap_log_fn)0x0000587du)
#define KAL_TASK_CREATE  ((kal_task_create_fn)0x00023391u)
#define VTASK_DELAY      ((vtask_delay_fn)0x0003a7d9u)
#define XTASK_GET_TICK   ((xtask_tick_fn)0x0003f6e9u)
#define DEV_FIND_NAME    ((dev_find_name_fn)0x0000e4cdu)
#define DEV_OPEN_ID      ((dev_open_id_fn)0x0000e529u)
#define DEV_READ         ((dev_read_fn)0x0000e555u)
#define DEV_WRITE        ((dev_write_fn)0x0000e5e1u)
#endif

#define REG32(addr) (*(volatile uint32_t *)(uintptr_t)(addr))

/* Cortex-M7 MPU registers */
#define MPU_RNR   0xe000ed98u
#define MPU_RBAR  0xe000ed9cu
#define MPU_RASR  0xe000eda0u

#if defined(TARGET_G3_WM1695)
/* Live L1C dump base pointer (AP view of L1C DTCM 0x20001ec8), RXDFE_DUMP_CTRL & I/Q DMA buffer */
#define L1C_DUMP_BASE_PTR  0x71201ec8u
#define L1C_RXDFE_DUMP_CTL 0x71202eacu
#elif defined(TARGET_G3_1400)
/* Live L1C dump base pointer (AP view of L1C DTCM 0x20002780), RXDFE_DUMP_CTRL & I/Q DMA buffer */
#define L1C_DUMP_BASE_PTR  0x71202780u
#define L1C_RXDFE_DUMP_CTL 0x71203634u
#else
/* Live L1C dump base pointer (AP view of L1C DTCM 0x20001ddc), RXDFE_DUMP_CTRL & I/Q DMA buffer */
#define L1C_DUMP_BASE_PTR  0x71201ddcu
#define L1C_RXDFE_DUMP_CTL 0x71202e64u
#endif
#define IQ_DUMP_FALLBACK   0x50020000u

/* ---- ring placement -------------------------------------------------------
 *
 * The N3 0900 AP partitions the 4 MiB SHARERAM aperture itself (stock DTCM table
 * at 0x20001470): CPIOT 0x73000000+512K, SHARERAM 0x73100000+1M,
 * HARQRAM0 0x73200000+1M, HARQRAM1 0x73300000+1M.  L1C keeps two live I/Q blocks
 * in HARQRAM0 (0x73200000 and 0x73280000, 4 x 122,880 B each) and two independent
 * code paths bound stock's I/Q pool at 0x73340000.  The 1.875 MiB ring we used to
 * ship at 0x731d8000 ran through SHARERAM, all of HARQRAM0 and the bottom of
 * HARQRAM1, so stock's own DMA could overwrite the middle of every capture.  The
 * only 512 KiB no stock image addresses is 0x73340000..0x733bffff.
 *
 * Size arithmetic.  One RXDFE subframe is 122,880 B: 15,360 complex sample pairs
 * (one per 64-bit DMA beat) x 8 B (two lanes x [I:s16, Q:s16]).
 *     bw=4  15.36 MSPS x 2 lanes x 8 B = 122,880 B/ms -> 1 subframe = 1.000 ms
 *     bw=5  30.72 MSPS x 2 lanes x 8 B = 245,760 B/ms -> 1 subframe = 0.500 ms
 *     4 subframes = 491,520 B = 4.000 ms @ bw=4, 2.000 ms @ bw=5
 *     524,288 B window - 491,520 B ring = 32,768 B frame buffer, exactly
 *     5 subframes = 614,400 B > 524,288 B, so 4 is the largest whole-subframe ring
 *     that still leaves a frame buffer inside the quiet window.
 * Whole subframes matter: a non-integral ring costs ~5 % and a glitch per lap
 * (findings/sdr/tinkerglass-4ant-20mhz.md), because the packer's discriminator
 * state and the antenna-switch cadence are tied to the subframe boundary.
 *
 * This is a correctness fix, so it is on by default.  -DODJI_RING_QUIET=0 restores
 * the old base and lengths for an A/B measurement.
 *
 * The one-shot CMD_IQ_CAPTURE snapshot path cannot move: the analog decoder wants
 * 16 ms (0x1e0000 B) and no 1.9 MiB window in the aperture is quiet, so it keeps
 * stock's own dump destination 0x731d8000.  It is the remaining exposure the bench
 * probe measures (findings/sdr/m7-dcache.md §2.3). */
#ifndef ODJI_RING_QUIET
#define ODJI_RING_QUIET 1
#endif

/* The quiet window is an N3 0900 result.  Every G3 M7 image in the archive is
 * PRAK/TBIE-encrypted and decrypted only on-device, so the image alone cannot
 * show that 0x73340000 is quiet on G3 — the bench probe settled it empirically
 * instead (quiet_window_probe.py on e3t_zv902 fw 01.00.1600, 2026-12-15: the
 * window held across 30 samples while stock's HARQRAM0 kept moving).  G3 keeps
 * the quiet ring only when the D-cache is compiled in, because the D-cache needs
 * the ring inside the cacheable window anyway.  Without ODJI_M7_DCACHE the old
 * hard override stands: stock's dump destination, and m7c_on() refuses the cache
 * switch at run time. */
#if defined(TARGET_G3_1400) || (defined(TARGET_G3_WM1695) && !ODJI_M7_DCACHE)
#undef  ODJI_RING_QUIET
#define ODJI_RING_QUIET 0
#endif

#define IQ_SUBFRAME_BYTES   122880u
#define IQ_RING_SUBFRAMES   4u
#define IQ_RING_BYTES       (IQ_RING_SUBFRAMES * IQ_SUBFRAME_BYTES)  /* 0x78000 */
#define IQ_WINDOW_BYTES     0x00080000u                              /* 512 KiB */

#if ODJI_RING_QUIET
#define IQ_DUMP_DST         0x73340000u
#define IQ_RING_LEN         IQ_RING_BYTES                    /* 4 subframes */
#define IQ_RAW_RING_LEN     IQ_RING_BYTES                    /* also 64-byte aligned */
#define IQ_FRAME_BUF        (IQ_DUMP_DST + IQ_RING_BYTES)    /* 0x733b8000 */
#define IQ_FRAME_LEN        (IQ_WINDOW_BYTES - IQ_RING_BYTES) /* 32 KiB */
#else
#define IQ_DUMP_DST         0x731d8000u
#define IQ_RING_LEN         0x001e0000u                      /* 16 subframes */
#define IQ_RAW_RING_LEN     0x00180000u                      /* 24 x 64 KiB */
#define IQ_FRAME_BUF        0u                               /* frame buffer stays in .bss */
#define IQ_FRAME_LEN        0u
#endif

#if (IQ_RING_BYTES % IQ_SUBFRAME_BYTES) != 0
#error "streaming ring must be a whole number of RXDFE subframes"
#endif
#if ODJI_RING_QUIET && ((IQ_RING_BYTES + IQ_FRAME_LEN) != IQ_WINDOW_BYTES)
#error "ring + frame buffer must fill the quiet window exactly"
#endif

/* The one-shot snapshot path is pinned to stock's dump destination whatever the
 * streaming ring does. */
#define IQ_CAPTURE_DST      0x731d8000u
#define IQ_CAPTURE_MAX      0x001e8000u  /* ~1.95 MiB (verified via shminfo @ 0x731b6850) */
#define IQ_DUMP_MAX         0x001e8000u  /* CMD_READ_MEM clamp */

/* Binary USB 3.0 protocol */
#define ODJI_MAGIC        0x494a444fu  /* "ODJI" little-endian */
#define CMD_PING          1u
#define CMD_R32           2u
#define CMD_W32           3u
#define CMD_READ_MEM      4u
#define CMD_IQ_CAPTURE    5u
#define CMD_BENCH_TX      6u
#define CMD_IQ_ARM_ONLY   7u
#define CMD_W32_BATCH     8u
#define CMD_TUNE_5G       9u
#define CMD_SET_BW        10u
#define CMD_SCAN_CH       11u
#define CMD_IQ_STREAM_I8     12u
#define CMD_IQ_STREAM_RAW    13u  /* a0=bytes, a1=ant_mask(4/8/0xc), a2=bw(0=keep,3=7.68M,4=15.36M), a3=tap(0/1=post,2=adc) */
#define CMD_RESTORE_DIGITAL  14u
#define CMD_IQ_DEMOD_S8      15u  /* a0=bytes, a1=ant_mask, a2=bw(0=keep), a3=word|tap<<8 */
#define CMD_SET_BW_EX        16u  /* a0=bw(3/4/5), a1=0x0D1B0003 magic; stops the dump first */
#define CMD_SEARCH_HOLD      17u  /* a0=0:off/1:on/2:query, a1=bit0:wait active RX phase */
#define CMD_SET_GAIN         18u  /* a0=0:stock/1..63:gain dB, a1=0:stock DC/1:slow DC */
#define CMD_USB_POOL         19u  /* a0=0:report a0=1:widen(a1=size,a2=magic) a0=2:revert */
#define CMD_FM_FE_BENCH      64u  /* a0=iters, a1=samples: run fm_fe_m7 over the live I/Q buffer, report DWT cycles (poc-backlog 1.2) */

/* D-cache window for the packed phase path (findings/sdr/m7-dcache.md).
 *
 * OFF by default: the shipped hook runs with the core's D-cache disabled, exactly as
 * stock does.  With -DODJI_M7_DCACHE=1 the hook can, per command, map a window as
 * write-back cacheable in MPU R13 and switch CCR.DC on for the duration of
 * run_iq_demod_s8; the command must also set bit 25 of its a3 word, so an unmodified
 * host still gets the old uncached path out of the new image.
 *
 * The window is the ring + frame buffer span the packer already uses: 4 subframes of
 * ring plus the 32 KiB frame buffer fill the quiet 512 KiB at 0x73340000 exactly, so
 * m7_cache.h's plan covers every byte the packer touches and nothing else.  The
 * interlocks below refuse the switch if the two ever disagree, or if any stock region
 * is (or overlaps with) cacheable memory. */
#ifndef ODJI_M7_DCACHE
#define ODJI_M7_DCACHE 0
#endif

#if ODJI_M7_DCACHE
#include "m7_cache.h"

#if defined(TARGET_G3_1400)
#define ODJI_M7C_TARGET M7C_TARGET_G3_1400
#elif defined(TARGET_G3_WM1695)
#define ODJI_M7C_TARGET M7C_TARGET_G3_1600
#else
#define ODJI_M7C_TARGET M7C_TARGET_N3_0900
#endif

#if !ODJI_RING_QUIET && !defined(TARGET_G3_1400) && !defined(TARGET_G3_WM1695)
#error "ODJI_M7_DCACHE needs ODJI_RING_QUIET: the old ring overlaps stock's HARQRAM0"
#endif
#if ODJI_RING_QUIET && ((IQ_DUMP_DST != M7C_QUIET_BASE) || (IQ_WINDOW_BYTES != M7C_QUIET_LEN))
#error "packer ring window and the quiet window m7_cache.h allows disagree"
#endif

#define ODJI_M7C_FLAG       (1u << 25)    /* a3 bit 25: cache this command */

static void m7c_hw_wr(uint32_t addr, uint32_t val) { REG32(addr) = val; }
static uint32_t m7c_hw_rd(uint32_t addr) { return REG32(addr); }
static void m7c_hw_barrier(void) { __asm__ volatile("dsb sy\n\tisb sy\n\t" ::: "memory"); }
static void m7c_hw_irq_off(void) { __asm__ volatile("cpsid i\n\t" ::: "memory"); }
static void m7c_hw_irq_on(void)  { __asm__ volatile("cpsie i\n\t" ::: "memory"); }

static const struct m7_cache_hw g_m7c_hw = {
    m7c_hw_wr, m7c_hw_rd, m7c_hw_barrier, m7c_hw_irq_off, m7c_hw_irq_on
};
#endif

/* USB transfer chunk, bytes.
 *
 * The stock value (64 KiB) is what every earlier measurement in
 * findings/sdr/ was taken with.  It is a *choice*, not a hardware limit:
 * the DWC3 TRB length field is 24 bits, so a single TRB can describe 16 MiB.
 * If the 25 MB/s wall is a fixed per-transfer cost, raising this is the
 * single biggest lever available from our own code (see
 * findings/sdr/m7-usb-throughput.md).  Override at build time with
 * -DODJI_USB_XFER_CHUNK=1048576 for the chunk sweep. */
#ifndef ODJI_USB_XFER_CHUNK
#define ODJI_USB_XFER_CHUNK 65536u
#endif

/* USB bulk-class pool element size, bytes.
 *
 * The stock class moves at most one pool element per DMA transfer: the
 * device->host path clamps every submission to the element capacity
 * (`ldr r0,[elem,#8]` / `cmp` / `mov` at ap_BLLK.bin 0xabcc) and re-queues
 * once per element, so a 64 KiB DEV_WRITE becomes 32 submissions on one
 * endpoint, each paying its own completion + ZLP + task wakeup.  With the
 * stock 0x800 element that is the ~31 MB/s ceiling measured at host depth
 * >= 8 (findings/sdr/urb-pool.md §5, findings/sdr/usbdev-bulk-pool.md).
 *
 * ODJI_USB_POOL_WIDEN=1 compiles the CMD_USB_POOL widen action and the five
 * replacement buffers (5 x 16 KiB of .bss).  It is *off by default*: the
 * default image only gains the read-only report, which touches nothing.
 * The widen itself still needs an explicit command with a magic word, and
 * refuses unless the live class matches the stock shape. */
#ifndef ODJI_USB_POOL_WIDEN
#define ODJI_USB_POOL_WIDEN 0
#endif
#ifndef ODJI_USB_POOL_NODE
#define ODJI_USB_POOL_NODE 16384u
#endif

#if defined(TARGET_G3_WM1695)
#define L1C_SCAN_BW          0x71254c54u  /* bits[23:16]=bw (stock 0x00040402) */
#define L1C_SCAN_SLOT0       0x71254c5cu  /* nf0 << 16 | ... (stock 0x03fc0200) */
#define L1C_SCAN_SLOT1       0x71254c60u  /* flag << 16 | nf1 (stock 0x00010a00) */
#define L1C_RF_CUR_NF        0x7124f034u  /* cur_nf in low16 (cur_bw @ +0x10) */
#elif defined(TARGET_G3_1400)
#define G3_SCAN_SLOT0_A      0x71286ab0u  /* bw0 << 16 | nf0 (stock 0x00040a00) */
#define G3_SCAN_SLOT1_A      0x71286ab8u  /* nf1 << 16 | flag (stock 0x08560001) */
#define G3_SCAN_SLOT1_BW     0x71286abcu  /* bw1 (stock 0x00000005) */
#define G3_SCAN_SLOT0_B      0x71286ac4u  /* bw0 << 16 | nf0 mirror (stock 0x00040a00) */
#define G3_SCAN_SLOT1_B      0x71286ac8u  /* bw1 << 16 | nf1 mirror (stock 0x00050856) */
#define L1C_SCAN_BW          G3_SCAN_SLOT0_A
#define L1C_RF_CUR_NF        0x71248f7cu  /* cur_bw << 16 | cur_nf */
#else
#define L1C_SCAN_BW          0x7125331cu
#define L1C_SCAN_SLOT0       0x71253324u
#define L1C_SCAN_SLOT1       0x71253328u
#define L1C_RF_CUR_NF        0x71238dacu
#endif

struct __attribute__((packed)) odji_req {
    uint32_t magic;
    uint32_t cmd;
    uint32_t a0;
    uint32_t a1;
    uint32_t a2;
    uint32_t a3;
};

struct __attribute__((packed)) odji_rsp {
    uint32_t magic;
    uint32_t cmd;
    uint32_t status;
    uint32_t len;
};

/* kal_task_attr_t (40 bytes, verified at 0x00048790 & kal_task_create 0x23390) */
struct kal_task_attr {
    const char *name;
    void       *stack_buf;
    uint32_t    stack_size;
    uint32_t    priority;
    uint32_t    flags;
    void      (*entry)(void *);
    void       *arg;
    uint32_t    rsv[3];
};

static void    *g_task_handle;
static uint32_t g_mmio_buf[512];   /* 2 KiB scratch for safe 32-bit MMIO reads */
static uint8_t  g_rx_buf[2048];
static uint16_t g_fe_copy_buf[2u * 8192u];   /* 32 KiB chunk staging for the febench modes */
static uint8_t  g_stream_buf[65536]; /* 64 KiB TX packing buffer in former LK SRAM 0x61180000 */
static uint32_t g_search_held;
static uint32_t g_gain_saved;
static uint32_t g_gain_patched;
static uint32_t g_gain_orig_a[ODJI_G3_GAIN_TABLE_COUNT];
static uint32_t g_gain_orig_b[ODJI_G3_GAIN_TABLE_COUNT];
static uint32_t g_dc_orig[ODJI_G3_DC_WORD_COUNT];

static int usb_send_all(void *dev, const uint8_t *src, uint32_t len);

/* Map 0x73000000..0x733fffff (4 MiB SHARERAM/HARQRAM) RW via unused MPU region R12 */
static void map_shareram_mpu_r12(void)
{
    REG32(MPU_RNR)  = 12u;
    REG32(MPU_RBAR) = 0x73000000u | 0x10u | 12u;
    /* XN=1 (bit28), AP=3 full RW (bits26:24), TEX=0 C=0 B=0 S=0, SIZE=21 (4 MiB -> 0x2a), EN=1 */
    REG32(MPU_RASR) = 0x1308002bu;
    __asm__ volatile("dsb sy\n\tisb sy\n\t" ::: "memory");
}

/* Address write guard (adv25 F6).
 *
 * Default build: receive-only.  TXDFE and the CP/TX release registers are the
 * two places where a write makes the die radiate, so they are refused with
 * 0xe0000001 and nothing else is restricted.
 *
 * Build with -DODJI_TX_ENABLE when the research target is the transmit path.
 * The guard then keeps only the CP/TX reset window (0x50013150..5f), because
 * releasing the TX core from under a running CP corrupts the die; the whole
 * TXDFE window becomes writable.  Register map and open questions:
 * findings/sdr/tx-path.md. */
static int is_write_forbidden(uint32_t addr)
{
#ifdef ODJI_TX_ENABLE
    if (addr >= 0x50013150u && addr < 0x50013160u) return 1; /* CP/TX core release regs */
    (void)addr;
    return 0;
#else
    if (addr >= 0x52080000u && addr < 0x520a0000u) return 1; /* TXDFETOP/TXDFE/TXSRP/TXBRP */
    if (addr >= 0x50013150u && addr < 0x50013160u) return 1; /* CP/TX core release regs */
    return 0;
#endif
}

static uint32_t get_live_dump_base(void)
{
    uint32_t base = REG32(L1C_DUMP_BASE_PTR);
    if (base < 0x50000000u || base > 0x53000000u || (base & 0xfffu) != 0u) {
        base = IQ_DUMP_FALLBACK;
    }
    return base;
}

/* Receive-only 5 GHz NF band validator (5.13-5.249 GHz & expanded Band 4: 5.4705-5.9695 GHz) */
static int is_valid_n3_5g_nf(uint32_t nf)
{
    if (nf >= 0x0810u && nf <= 0x0887u) return 1; /* 5130.0 .. 5249.0 MHz */
    if (nf >= 0x08ecu && nf <= 0x0adfu) return 1; /* 5470.5 .. 5969.5 MHz (all 48 analog FPV ch) */
    return 0;
}

static uint32_t set_bw_code(uint32_t bw)
{
#ifdef TARGET_G3_1400
    uint32_t w_ab0 = (REG32(G3_SCAN_SLOT0_A) & 0x0000ffffu) | (bw << 16);
    uint32_t w_ac4 = (REG32(G3_SCAN_SLOT0_B) & 0x0000ffffu) | (bw << 16);
    uint32_t w_ac8 = (REG32(G3_SCAN_SLOT1_B) & 0x0000ffffu) | (bw << 16);
    REG32(G3_SCAN_SLOT0_A)  = w_ab0;
    REG32(G3_SCAN_SLOT1_BW) = bw;
    REG32(G3_SCAN_SLOT0_B)  = w_ac4;
    REG32(G3_SCAN_SLOT1_B)  = w_ac8;
#else
    uint32_t cur = REG32(L1C_SCAN_BW);
    REG32(L1C_SCAN_BW) = (cur & 0x0000ffffu) | (bw << 16);
#endif
    __asm__ volatile("dsb sy\n\t" ::: "memory");
    return REG32(L1C_SCAN_BW);
}

static uint32_t read_cur_nf(void)
{
#if defined(TARGET_G3_1400) || defined(TARGET_G3_WM1695)
    return REG32(L1C_RF_CUR_NF) & 0xffffu;
#else
    return (REG32(L1C_RF_CUR_NF) >> 16) & 0xffffu;
#endif
}

static void wait_active_rx_phase(uint32_t max_ms)
{
    for (uint32_t ms = 0u; ms < max_ms; ms += 5u) {
        if (REG32(ODJI_G3_RX_PWR_REG) >= ODJI_G3_RX_ACTIVE_THRESH) break;
        VTASK_DELAY(5);
    }
}

static void hold_write_stock(void)
{
    REG32(ODJI_G3_HOLD_BRANCH_ADDR) = ODJI_G3_HOLD_BRANCH_STOCK;
    REG32(ODJI_G3_ANT_CLAMP_ADDR)   = ODJI_G3_ANT_CLAMP_STOCK;
    __asm__ volatile("dsb sy\n\t" ::: "memory");
    g_search_held = 0u;
}

static void gain_dc_restore_orig(void)
{
    for (uint32_t i = 0u; i < ODJI_G3_GAIN_TABLE_COUNT; i++) {
        uint32_t base = ODJI_G3_GAIN_TABLE_BASE + i * ODJI_G3_GAIN_TABLE_STRIDE;
        REG32(base)      = g_gain_orig_a[i];
        REG32(base + 4u) = g_gain_orig_b[i];
    }
    for (uint32_t i = 0u; i < ODJI_G3_DC_WORD_COUNT; i++) {
        REG32(ODJI_G3_DC_WORD_BASE + i * ODJI_G3_DC_WORD_STRIDE) = g_dc_orig[i];
    }
    __asm__ volatile("dsb sy\n\t" ::: "memory");
    g_gain_patched = 0u;
}

static uint32_t search_hold_apply(uint32_t mode, uint32_t flags, uint32_t out[4])
{
    uint32_t bw = REG32(ODJI_G3_HOLD_BRANCH_ADDR);
    uint32_t cw = REG32(ODJI_G3_ANT_CLAMP_ADDR);
    if (!odji_hold_words_valid(bw, cw)) {
        out[0] = 0u;
        out[1] = bw;
        out[2] = cw;
        out[3] = REG32(ODJI_G3_RX_PWR_REG);
        return ODJI_ERR_UNSUPPORTED_LAYOUT;
    }
    if (mode == 2u) {
        out[0] = (uint32_t)odji_hold_is_active(bw, cw);
        out[1] = bw;
        out[2] = cw;
        out[3] = REG32(ODJI_G3_RX_PWR_REG);
        return 0u;
    }
    if (mode == 1u) {
        REG32(ODJI_G3_ANT_CLAMP_ADDR) = ODJI_G3_ANT_CLAMP_PATCH;
        __asm__ volatile("dsb sy\n\t" ::: "memory");
        if ((flags & 1u) != 0u) {
            if (bw == ODJI_G3_HOLD_BRANCH_PATCH &&
                REG32(ODJI_G3_RX_PWR_REG) < ODJI_G3_RX_ACTIVE_THRESH) {
                REG32(ODJI_G3_HOLD_BRANCH_ADDR) = ODJI_G3_HOLD_BRANCH_STOCK;
                __asm__ volatile("dsb sy\n\t" ::: "memory");
            }
            wait_active_rx_phase(600u);
        }
        REG32(ODJI_G3_HOLD_BRANCH_ADDR) = ODJI_G3_HOLD_BRANCH_PATCH;
        __asm__ volatile("dsb sy\n\t" ::: "memory");
        g_search_held = 1u;
    } else if (mode == 0u) {
        hold_write_stock();
    } else {
        out[0] = out[1] = out[2] = out[3] = 0u;
        return 0xe0000004u;
    }
    bw = REG32(ODJI_G3_HOLD_BRANCH_ADDR);
    cw = REG32(ODJI_G3_ANT_CLAMP_ADDR);
    out[0] = (uint32_t)odji_hold_is_active(bw, cw);
    out[1] = bw;
    out[2] = cw;
    out[3] = REG32(ODJI_G3_RX_PWR_REG);
    return 0u;
}

static uint32_t gain_dc_apply(uint32_t gain_db, uint32_t slow_dc, uint32_t out[4])
{
    if (!odji_gain_db_valid(gain_db) || slow_dc > 1u) {
        out[0] = out[1] = out[2] = out[3] = 0u;
        return 0xe0000004u;
    }
    if (!g_gain_saved) {
        uint32_t cur_a[ODJI_G3_GAIN_TABLE_COUNT];
        uint32_t cur_b[ODJI_G3_GAIN_TABLE_COUNT];
        uint32_t cur_dc[ODJI_G3_DC_WORD_COUNT];
        for (uint32_t i = 0u; i < ODJI_G3_GAIN_TABLE_COUNT; i++) {
            uint32_t base = ODJI_G3_GAIN_TABLE_BASE + i * ODJI_G3_GAIN_TABLE_STRIDE;
            cur_a[i] = REG32(base);
            cur_b[i] = REG32(base + 4u);
        }
        for (uint32_t i = 0u; i < ODJI_G3_DC_WORD_COUNT; i++) {
            cur_dc[i] = REG32(ODJI_G3_DC_WORD_BASE + i * ODJI_G3_DC_WORD_STRIDE);
        }
        if (!odji_gain_tables_stock_valid(cur_a) || !odji_dc_words_valid(cur_dc)) {
            out[0] = 0u;
            out[1] = 0u;
            out[2] = cur_a[0];
            out[3] = cur_b[0];
            return ODJI_ERR_UNSUPPORTED_LAYOUT;
        }
        for (uint32_t i = 0u; i < ODJI_G3_GAIN_TABLE_COUNT; i++) {
            g_gain_orig_a[i] = cur_a[i];
            g_gain_orig_b[i] = cur_b[i];
        }
        for (uint32_t i = 0u; i < ODJI_G3_DC_WORD_COUNT; i++) {
            g_dc_orig[i] = cur_dc[i];
        }
        g_gain_saved = 1u;
    }

    if (gain_db == 0u && slow_dc == 0u) {
        gain_dc_restore_orig();
    } else {
        for (uint32_t i = 0u; i < ODJI_G3_GAIN_TABLE_COUNT; i++) {
            uint32_t base = ODJI_G3_GAIN_TABLE_BASE + i * ODJI_G3_GAIN_TABLE_STRIDE;
            if (gain_db > 0u) {
                REG32(base)      = odji_gain_pack_a(g_gain_orig_a[i], (uint8_t)gain_db);
                REG32(base + 4u) = odji_gain_pack_b(g_gain_orig_b[i], (uint8_t)gain_db);
            } else {
                REG32(base)      = g_gain_orig_a[i];
                REG32(base + 4u) = g_gain_orig_b[i];
            }
        }
        uint32_t dc_val = slow_dc ? ODJI_G3_DC_SLOW : ODJI_G3_DC_STOCK;
        for (uint32_t i = 0u; i < ODJI_G3_DC_WORD_COUNT; i++) {
            REG32(ODJI_G3_DC_WORD_BASE + i * ODJI_G3_DC_WORD_STRIDE) = dc_val;
        }
        __asm__ volatile("dsb sy\n\t" ::: "memory");
        g_gain_patched = 1u;
    }

    if (g_search_held) {
        REG32(ODJI_G3_HOLD_BRANCH_ADDR) = ODJI_G3_HOLD_BRANCH_STOCK;
        __asm__ volatile("dsb sy\n\t" ::: "memory");
        VTASK_DELAY(220);
        wait_active_rx_phase(600u);
        REG32(ODJI_G3_HOLD_BRANCH_ADDR) = ODJI_G3_HOLD_BRANCH_PATCH;
        __asm__ volatile("dsb sy\n\t" ::: "memory");
    }

    out[0] = gain_db;
    out[1] = slow_dc;
    out[2] = REG32(ODJI_G3_GAIN_TABLE_BASE);
    out[3] = REG32(ODJI_G3_GAIN_TABLE_BASE + 4u);
    return 0u;
}

static void restore_digital_stock(void)
{
    if (g_gain_patched && g_gain_saved) {
        gain_dc_restore_orig();
    }
    if (g_search_held) {
        hold_write_stock();
    }
#if defined(TARGET_G3_WM1695)
    set_bw_code(4u);
    REG32(L1C_SCAN_SLOT0) = 0x03fc0200u;
    REG32(L1C_SCAN_SLOT1) = 0x00010a00u;
#elif defined(TARGET_G3_1400)
    REG32(G3_SCAN_SLOT0_A)  = 0x00040a00u;
    REG32(G3_SCAN_SLOT1_A)  = 0x08560001u;
    REG32(G3_SCAN_SLOT1_BW) = 0x00000005u;
    REG32(G3_SCAN_SLOT0_B)  = 0x00040a00u;
    REG32(G3_SCAN_SLOT1_B)  = 0x00050856u;
#else
    set_bw_code(5u);
    REG32(L1C_SCAN_SLOT0) = 0x0a000200u;
    REG32(L1C_SCAN_SLOT1) = 0x00010856u;
#endif
    __asm__ volatile("dsb sy\n\t" ::: "memory");
}

static uint32_t tune_5g_sync(uint32_t nf, uint32_t *out_ms)
{
    int rehold = 0;
    if (g_search_held && read_cur_nf() != nf) {
        REG32(ODJI_G3_HOLD_BRANCH_ADDR) = ODJI_G3_HOLD_BRANCH_STOCK;
        __asm__ volatile("dsb sy\n\t" ::: "memory");
        rehold = 1;
    }
#ifdef TARGET_G3_1400
    uint32_t bw0 = REG32(G3_SCAN_SLOT0_A) & 0xffff0000u;
    uint32_t bw1 = REG32(G3_SCAN_SLOT1_B) & 0xffff0000u;
    uint32_t flg = REG32(G3_SCAN_SLOT1_A) & 0x0000ffffu;
    REG32(G3_SCAN_SLOT0_A) = bw0 | nf;
    REG32(G3_SCAN_SLOT1_A) = flg | (nf << 16);
    REG32(G3_SCAN_SLOT0_B) = bw0 | nf;
    REG32(G3_SCAN_SLOT1_B) = bw1 | nf;
#else
    uint32_t w0 = (REG32(L1C_SCAN_SLOT0) & 0x0000ffffu) | (nf << 16);
    uint32_t w1 = (REG32(L1C_SCAN_SLOT1) & 0xffff0000u) | nf;
    REG32(L1C_SCAN_SLOT0) = w0;
    REG32(L1C_SCAN_SLOT1) = w1;
#endif
    __asm__ volatile("dsb sy\n\t" ::: "memory");
    uint32_t cur = 0u;
    uint32_t ms = 0u;
    for (; ms < 800u; ms++) {
        cur = read_cur_nf();
        if (cur == nf) break;
        VTASK_DELAY(1);
    }
    if (cur == nf && ms > 0u) {
        VTASK_DELAY(35); /* RFIC PLL/AGC stays muted ~15-30 ms after CUR_NF updates */
    }
    if (rehold) {
        wait_active_rx_phase(600u);
        REG32(ODJI_G3_HOLD_BRANCH_ADDR) = ODJI_G3_HOLD_BRANCH_PATCH;
        __asm__ volatile("dsb sy\n\t" ::: "memory");
    }
    if (out_ms) *out_ms = ms;
    return cur;
}

/* Fast 32-bit integer sqrt (no libgcc 64-bit helpers needed in -nostdlib Cortex-M7) */
static uint32_t isqrt32(uint32_t x)
{
    uint32_t r = 0u;
    uint32_t bit = 1u << 30;
    while (bit > x) bit >>= 2;
    while (bit != 0u) {
        if (x >= r + bit) {
            x -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

/* Continuous gapless real-time int8 I/Q streamer from the live quiet ring (0x73340000) */
static void run_iq_stream_i8(void *dev, uint32_t ant_sel, uint32_t decim,
                             uint32_t total_out_bytes, uint32_t shift)
{
    uint32_t base = get_live_dump_base();
    const uint32_t ring_base = IQ_DUMP_DST;
    const uint32_t ring_len  = IQ_RING_LEN; /* whole subframes; see the placement block */
    if (decim < 1u) decim = 1u;
    if (decim > 4u) decim = 4u;
    if (total_out_bytes == 0u) total_out_bytes = 0x00400000u; /* 4 MiB default */
    uint32_t ant_mask;
    uint32_t word_off;
    if (ant_sel <= 1u) {
        ant_mask = (ant_sel == 1u) ? 0x08u : 0x04u; /* legacy 0=ANT2, 1=ANT3 */
        word_off = 0u;
    } else {
        ant_mask = ant_sel & 0xffu;        /* extended: low byte = ant_mask */
        word_off = (ant_sel >> 8) & 1u;    /* bit8 = lane (0/1) */
    }

    /* Arm continuous circular DMA ring (post-filter tap=1) */
    REG32(L1C_RXDFE_DUMP_CTL + 0x00u) = 0u;
    REG32(base + 0x38u) = 1u;
    __asm__ volatile("dsb sy\n\tisb sy\n\t" ::: "memory");
    REG32(base + 0x38u) = 0u;
    REG32(base + 0x20u) = 0x55aau;
    REG32(base + 0x24u) = 0x00103100u;
    REG32(base + 0x28u) = ring_len;
    REG32(base + 0x2cu) = ring_base;
    (void)REG32(base + 0x5cu);
    REG32(base + 0x5cu) = 0u;
    REG32(base + 0x30u) = 1u;
    __asm__ volatile("isb sy\n\tdsb sy\n\t" ::: "memory");
    REG32(base + 0x30u) = 0u;

    REG32(L1C_RXDFE_DUMP_CTL + 0x04u) = 0u;
    REG32(L1C_RXDFE_DUMP_CTL + 0x08u) = 0xffffu;
    REG32(L1C_RXDFE_DUMP_CTL + 0x0cu) = 0u;
    REG32(L1C_RXDFE_DUMP_CTL + 0x10u) = 0u;
    REG32(L1C_RXDFE_DUMP_CTL + 0x14u) = 0u;
    REG32(L1C_RXDFE_DUMP_CTL + 0x20u) = 0u;
    __asm__ volatile("dsb sy\n\t" ::: "memory");
    REG32(L1C_RXDFE_DUMP_CTL + 0x00u) = 1u | (1u << 8) | (ant_mask << 16);

    uint32_t t0 = XTASK_GET_TICK();
    struct odji_rsp hdr = { ODJI_MAGIC, CMD_IQ_STREAM_I8, t0, total_out_bytes };
    if (usb_send_all(dev, (const uint8_t *)&hdr, sizeof(hdr)) < 0) goto stop;

    /* Wait for DMA to start */
    for (uint32_t w = 0; w < 100u; w++) {
        uint32_t cur = REG32(base + 0x5cu);
        if (cur >= ring_base && cur < ring_base + ring_len) break;
        VTASK_DELAY(1);
    }

    uint32_t rd_off = 0u;
    uint32_t out_sent = 0u;
    uint32_t in_stride_bytes = 8u * decim; /* 8 B per 2-slot hardware word pair */
    uint32_t stalls = 0u;

    while (out_sent < total_out_bytes) {
        uint32_t wr = REG32(base + 0x5cu);
        if (wr < ring_base || wr >= ring_base + ring_len) {
            VTASK_DELAY(1);
            if (++stalls > 500u) break;
            continue;
        }
        uint32_t wr_off = (wr - ring_base) & ~7u;
        uint32_t avail = (wr_off >= rd_off) ? (wr_off - rd_off) : (ring_len - rd_off + wr_off);
        /* If producer lapped > 75% of ring, jump forward to avoid stale overwrite */
        if (avail > (ring_len * 3u) / 4u) {
            rd_off = (wr_off + ring_len - (ring_len / 4u)) % ring_len;
            rd_off &= ~7u;
            avail = ring_len / 4u;
        }
        /* Wait without sleeping an entire 1 ms tick unless ring is nearly empty */
        if (avail < in_stride_bytes * 256u) {
            if (avail < in_stride_bytes * 64u) VTASK_DELAY(1);
            if (++stalls > 2000u) break;
            continue;
        }
        stalls = 0u;

        /* Pack up to 65536 output bytes (32768 int8 IQ pairs) per USB bulk burst */
        uint32_t max_pairs = (total_out_bytes - out_sent) / 2u;
        if (max_pairs > 32768u) max_pairs = 32768u;
        uint32_t avail_pairs = avail / in_stride_bytes;
        if (max_pairs > avail_pairs) max_pairs = avail_pairs;
        if (max_pairs == 0u) continue;

        int8_t *dst = (int8_t *)g_stream_buf;
        if (decim == 2u && shift == 0u) {
            /* Fast unrolled path for 10 MHz -> 7.68 MSPS int8 streaming */
            for (uint32_t k = 0; k < max_pairs; k++) {
                uint32_t off0 = rd_off + word_off * 4u;
                uint32_t w0 = *(const volatile uint32_t *)(uintptr_t)(ring_base + off0);
                rd_off += 8u;
                if (rd_off >= ring_len) rd_off = 0u;
                uint32_t off1 = rd_off + word_off * 4u;
                uint32_t w1 = *(const volatile uint32_t *)(uintptr_t)(ring_base + off1);
                rd_off += 8u;
                if (rd_off >= ring_len) rd_off = 0u;
                int32_t ai = ((int32_t)(int16_t)(w0 & 0xffffu) + (int32_t)(int16_t)(w1 & 0xffffu)) >> 1;
                int32_t aq = ((int32_t)(int16_t)(w0 >> 16)     + (int32_t)(int16_t)(w1 >> 16))     >> 1;
                if (ai > 127) ai = 127; else if (ai < -128) ai = -128;
                if (aq > 127) aq = 127; else if (aq < -128) aq = -128;
                dst[2u * k]      = (int8_t)ai;
                dst[2u * k + 1u] = (int8_t)aq;
            }
        } else {
            for (uint32_t k = 0; k < max_pairs; k++) {
                int32_t acc_i = 0, acc_q = 0;
                for (uint32_t d = 0; d < decim; d++) {
                    uint32_t w = *(const volatile uint32_t *)(uintptr_t)(ring_base + rd_off + word_off * 4u);
                    acc_i += (int16_t)(w & 0xffffu);
                    acc_q += (int16_t)(w >> 16);
                    rd_off += 8u;
                    if (rd_off >= ring_len) rd_off = 0u;
                }
                if (decim == 2u) { acc_i >>= 1; acc_q >>= 1; }
                else if (decim == 4u) { acc_i >>= 2; acc_q >>= 2; }
                if (shift > 0u) { acc_i >>= shift; acc_q >>= shift; }
                if (acc_i > 127) acc_i = 127; else if (acc_i < -128) acc_i = -128;
                if (acc_q > 127) acc_q = 127; else if (acc_q < -128) acc_q = -128;
                dst[2u * k]      = (int8_t)acc_i;
                dst[2u * k + 1u] = (int8_t)acc_q;
            }
        }
        uint32_t nbytes = max_pairs * 2u;
        if (usb_send_all(dev, g_stream_buf, nbytes) < 0) break;
        out_sent += nbytes;
    }

stop:
    REG32(L1C_RXDFE_DUMP_CTL + 0x00u) = 0u;
    REG32(base + 0x38u) = 1u;
    __asm__ volatile("dsb sy\n\tisb sy\n\t" ::: "memory");
}

/* On-AP FM-S8 discriminator: phase-difference bytes from the live DMA ring.
 * a0=total bytes, a1=ant_mask, a2=bw_code (0=keep), a3=word | tap<<8 | invert<<16.
 * tap 0 = post-filter (default), 1 = raw ADC. 127 codes == pi radians; the E3T runs sync/colour/frame assembly.
 *
 * With ODJI_M7_DCACHE the a3 bit 25 additionally asks for the D-cache window: the ring
 * (already in the quiet 512 KiB at 0x73340000) and the frame buffer are mapped as
 * write-back cacheable in MPU R13 and CCR.DC is on from just before the first ring read
 * to the end of the command.  Everything is restored before the function returns. */
static void run_iq_demod_s8(void *dev, uint32_t total_out_bytes, uint32_t ant_mask,
                            uint32_t bw_code, uint32_t word_tap_inv)
{
    uint32_t base = get_live_dump_base();
    if (total_out_bytes == 0u) total_out_bytes = 0x00400000u; /* 4 MiB default */
    if (ant_mask == 0u) ant_mask = 0x04u;
    uint32_t word_off = word_tap_inv & 1u;
    uint32_t tap = ((word_tap_inv >> 8) & 1u) ? 0u : 1u; /* default post-filter */
    uint32_t invert = (word_tap_inv >> 16) & 1u;
    uint32_t decim  = (word_tap_inv >> 24) & 1u;  /* 1 = keep every 2nd phase byte */

    uint32_t ring_base = IQ_DUMP_DST;
    uint32_t ring_len  = IQ_RING_LEN;
    uint8_t *dst_buf   = g_stream_buf;
    uint32_t dst_cap   = sizeof(g_stream_buf);
#if ODJI_M7_DCACHE
    uint32_t cache_on  = 0u;
    if ((word_tap_inv & ODJI_M7C_FLAG) != 0u) {
        int crc = m7c_on(&g_m7c_hw, ODJI_M7C_TARGET, IQ_DUMP_DST, IQ_WINDOW_BYTES);
        if (crc != M7C_OK) {
            /* Refused: say why and do not silently fall back, or a bench number would
             * be attributed to the wrong data path. */
            int why = m7c_stock_cacheable(&g_m7c_hw);
            int ovl = m7c_overlap_cacheable(&g_m7c_hw, IQ_DUMP_DST, IQ_WINDOW_BYTES);
            AP_LOG(4, "[ODJI-AP] dcache refused rc=%d stockR=%d ovlR=%d\r\n", crc, why, ovl);
            struct odji_rsp err = { ODJI_MAGIC, CMD_IQ_DEMOD_S8, 0xe0000005u, 0u };
            (void)usb_send_all(dev, (const uint8_t *)&err, sizeof(err));
            return;
        }
        cache_on = 1u;
        /* The frame buffer must sit inside the cached window, so it cannot be .bss. */
        dst_buf  = (uint8_t *)(uintptr_t)IQ_FRAME_BUF;
        dst_cap  = IQ_FRAME_LEN;
    }
#endif

    /* Arm continuous circular DMA ring. */
    REG32(L1C_RXDFE_DUMP_CTL + 0x00u) = 0u;
    REG32(base + 0x38u) = 1u;
    __asm__ volatile("dsb sy\n\tisb sy\n\t" ::: "memory");
    REG32(base + 0x38u) = 0u;
    /* The dump is stopped; changing bw here cannot land on an armed engine. */
    if (bw_code >= 1u && bw_code <= 6u) (void)set_bw_code(bw_code);
    REG32(base + 0x20u) = 0x55aau;
    REG32(base + 0x24u) = (tap ? 0x00103100u : 0x00123100u);
    REG32(base + 0x28u) = ring_len;
    REG32(base + 0x2cu) = ring_base;
    (void)REG32(base + 0x5cu);
    REG32(base + 0x5cu) = 0u;
    REG32(base + 0x30u) = 1u;
    __asm__ volatile("isb sy\n\tdsb sy\n\t" ::: "memory");
    REG32(base + 0x30u) = 0u;

    REG32(L1C_RXDFE_DUMP_CTL + 0x04u) = 0u;
    REG32(L1C_RXDFE_DUMP_CTL + 0x08u) = 0xffffu;
    REG32(L1C_RXDFE_DUMP_CTL + 0x0cu) = 0u;
    REG32(L1C_RXDFE_DUMP_CTL + 0x10u) = 0u;
    REG32(L1C_RXDFE_DUMP_CTL + 0x14u) = 0u;
    REG32(L1C_RXDFE_DUMP_CTL + 0x20u) = 0u;
    __asm__ volatile("dsb sy\n\t" ::: "memory");
    REG32(L1C_RXDFE_DUMP_CTL + 0x00u) = 1u | (tap << 8) | ((ant_mask & 0xffu) << 16);

    uint32_t t0 = XTASK_GET_TICK();
    struct odji_rsp hdr = { ODJI_MAGIC, CMD_IQ_DEMOD_S8, t0, total_out_bytes };
    if (usb_send_all(dev, (const uint8_t *)&hdr, sizeof(hdr)) < 0) goto stop_s8;

    for (uint32_t w = 0; w < 100u; w++) {
        uint32_t cur = REG32(base + 0x5cu);
        if (cur >= ring_base && cur < ring_base + ring_len) break;
        VTASK_DELAY(1);
    }

    uint32_t rd_off = 0u, out_sent = 0u, stalls = 0u;
    int32_t pi = 0, pq = 0;
    int have_prev = 0;

    while (out_sent < total_out_bytes) {
        uint32_t wr = REG32(base + 0x5cu);
        if (wr < ring_base || wr >= ring_base + ring_len) {
            VTASK_DELAY(1);
            if (++stalls > 500u) break;
            continue;
        }
        uint32_t wr_off = (wr - ring_base) & ~7u;
        uint32_t avail = (wr_off >= rd_off) ? (wr_off - rd_off) : (ring_len - rd_off + wr_off);
        if (avail > (ring_len * 3u) / 4u) {
            rd_off = (wr_off + ring_len - (ring_len / 4u)) % ring_len;
            rd_off &= ~7u;
            avail = ring_len / 4u;
            have_prev = 0; /* producer lapped us: restart the discriminator */
        }
        if (avail < 8u * 256u) {
            if (avail < 8u * 64u) VTASK_DELAY(1);
            if (++stalls > 2000u) break;
            continue;
        }
        stalls = 0u;

        /* max_out is the output byte count; decim reads `step` input samples
         * per output byte, so the discriminator still sees every sample. */
        const uint32_t step = decim ? 2u : 1u;
        uint32_t max_out = total_out_bytes - out_sent;
        if (max_out > dst_cap) max_out = dst_cap;
        uint32_t avail_out = (avail / 8u) / step;
        if (max_out > avail_out) max_out = avail_out;
        if (max_out == 0u) continue;

        int8_t *dst = (int8_t *)dst_buf;
        uint32_t out_n = 0;
        /* The ring is uncached SHARERAM.  One 32-bit read per sample made the
         * loop latency-bound (~4 MSPS).  Read four samples (32 B) per burst so
         * the AXI latency is amortised over 4 samples, and keep the wrap check
         * outside the inner loop.  Phase bytes are identical to the scalar
         * path: same discriminator state, same order.
         * With the D-cache window on, the same 32-byte burst is exactly one cache
         * line, so the win is one line fill per four samples instead of four
         * uncached word reads. */
#if ODJI_M7_DCACHE
        /* The ring is DMA-written, so every line the cache may still hold from an
         * earlier frame is older than what the engine has just written.  Drop them all
         * (no writeback: this core never writes the ring) before reading.  The frame
         * buffer's lines go too, but they were cleaned before the previous USB write. */
        if (cache_on) m7c_invalidate_all(&g_m7c_hw);
#endif
        uint32_t n_in = max_out * step;
        uint32_t k = 0;
        uint32_t dec_cnt = 0;
        __asm__ volatile("dmb sy\n\t" ::: "memory");
        while (k < n_in) {
            uint32_t run = (ring_len - rd_off) >> 3;   /* samples to ring end */
            uint32_t left = n_in - k;
            if (run > left) run = left;
            if (run == 0u) { rd_off = 0u; continue; }
            uint32_t j = 0;
            for (; j + 4u <= run; j += 4u) {
                uint32_t v[8];
                __builtin_memcpy(v, (const void *)(uintptr_t)(ring_base + rd_off), 32u);
                for (uint32_t m = 0; m < 4u; m++) {
                    uint32_t w = v[m * 2u + word_off];
                    int16_t ci = (int16_t)(w & 0xffffu);
                    int16_t cq = (int16_t)(w >> 16);
                    int8_t ph;
                    if (!have_prev) {
                        ph = 0;
                        have_prev = 1;
                    } else {
                        ph = odji_fm_s8_phase((int16_t)pi, (int16_t)pq, ci, cq);
                        if (invert) ph = (int8_t)(-ph);
                    }
                    pi = ci;
                    pq = cq;
                    if (dec_cnt == 0u) dst[out_n++] = ph;
                    if (++dec_cnt >= step) dec_cnt = 0u;
                }
                rd_off += 32u;
            }
            for (; j < run; j++) {
                uint32_t w = *(const volatile uint32_t *)(uintptr_t)(ring_base + rd_off + word_off * 4u);
                int16_t ci = (int16_t)(w & 0xffffu);
                int16_t cq = (int16_t)(w >> 16);
                int8_t ph;
                if (!have_prev) {
                    ph = 0;
                    have_prev = 1;
                } else {
                    ph = odji_fm_s8_phase((int16_t)pi, (int16_t)pq, ci, cq);
                    if (invert) ph = (int8_t)(-ph);
                }
                pi = ci;
                pq = cq;
                if (dec_cnt == 0u) dst[out_n++] = ph;
                if (++dec_cnt >= step) dec_cnt = 0u;
                rd_off += 8u;
            }
            k += run;
        }
#if ODJI_M7_DCACHE
        /* The frame buffer is cached: hand the DMA a coherent copy. */
        if (cache_on && out_n != 0u) m7c_clean_span(&g_m7c_hw, (uint32_t)(uintptr_t)dst, out_n);
#endif
        if (usb_send_all(dev, dst_buf, out_n) < 0) break;
        out_sent += out_n;
    }

stop_s8:
#if ODJI_M7_DCACHE
    if (cache_on) m7c_off(&g_m7c_hw);
#endif
    REG32(L1C_RXDFE_DUMP_CTL + 0x00u) = 0u;
    REG32(base + 0x38u) = 1u;
    __asm__ volatile("dsb sy\n\tisb sy\n\t" ::: "memory");
}

/* Zero-copy continuous raw 16-bit I/Q DMA streamer (CMD_IQ_STREAM_RAW):
 * Hands 64 KiB SHARERAM ring slices directly to CherryUSB DWC3 DMA without
 * Cortex-M7 CPU copying, bypassing the ~8.2 MB/s uncached AXI packing ceiling.
 * Designed for 7.68 MSPS (bw=3, 30.72 MB/s 1-ant) & 15.36 MSPS (bw=4, 61.44 MB/s 1-ant).
 */
static void run_iq_stream_raw(void *dev, uint32_t total_out_bytes, uint32_t ant_mask,
                              uint32_t bw_code, uint32_t tap_sel)
{
    uint32_t base = get_live_dump_base();
    if (total_out_bytes == 0u) total_out_bytes = 0x00400000u; /* 4 MiB default */
    if (ant_mask == 0u)        ant_mask        = 0x04u;       /* ANT2 single-ant default */
    uint32_t tap = (tap_sel == 2u) ? 0u : 1u;

    const uint32_t ring_base = IQ_DUMP_DST;
    const uint32_t ring_len  = IQ_RAW_RING_LEN; /* whole 64 KiB slices, see placement */

    REG32(L1C_RXDFE_DUMP_CTL + 0x00u) = 0u;
    REG32(base + 0x38u) = 1u;
    __asm__ volatile("dsb sy\n\t" ::: "memory");
    VTASK_DELAY(2);

    REG32(base + 0x38u) = 0u;
    if (bw_code >= 1u && bw_code <= 6u) (void)set_bw_code(bw_code);
    REG32(base + 0x20u) = 0x55aau;
    REG32(base + 0x24u) = (tap ? 0x00103100u : 0x00123100u);
    REG32(base + 0x28u) = ring_len;
    REG32(base + 0x2cu) = ring_base;
    (void)REG32(base + 0x5cu);
    REG32(base + 0x5cu) = 0u;
    REG32(base + 0x30u) = 1u;
    __asm__ volatile("isb sy\n\tdsb sy\n\t" ::: "memory");
    REG32(base + 0x30u) = 0u;

    REG32(L1C_RXDFE_DUMP_CTL + 0x04u) = 0u;
    REG32(L1C_RXDFE_DUMP_CTL + 0x08u) = 0xffffu;
    REG32(L1C_RXDFE_DUMP_CTL + 0x0cu) = 0u;
    REG32(L1C_RXDFE_DUMP_CTL + 0x10u) = 0u;
    REG32(L1C_RXDFE_DUMP_CTL + 0x14u) = 0u;
    REG32(L1C_RXDFE_DUMP_CTL + 0x20u) = 0u;
    __asm__ volatile("dsb sy\n\t" ::: "memory");
    REG32(L1C_RXDFE_DUMP_CTL + 0x00u) = 1u | (tap << 8) | (ant_mask << 16);

    uint32_t t0 = XTASK_GET_TICK();
    struct odji_rsp hdr = { ODJI_MAGIC, CMD_IQ_STREAM_RAW, t0, total_out_bytes };
    if (usb_send_all(dev, (const uint8_t *)&hdr, sizeof(hdr)) < 0) goto stop_raw;

    for (uint32_t w = 0; w < 100u; w++) {
        uint32_t cur = REG32(base + 0x5cu);
        if (cur >= ring_base && cur < ring_base + ring_len) break;
        VTASK_DELAY(1);
    }

    uint32_t rd_off = 0u;
    uint32_t out_sent = 0u;
    uint32_t stalls = 0u;
#if ODJI_RAW_STATS_TAIL
    /* Local to this run. Only matched bench builds send a stats trailer. */
    uint32_t wait_ticks = 0, slices = 0, skips = 0;
    uint32_t ts0 = XTASK_GET_TICK();
    uint32_t tprev = ts0;
#endif

    while (out_sent < total_out_bytes) {
#if ODJI_RAW_STATS_TAIL
        uint32_t t = XTASK_GET_TICK();
#endif
        uint32_t wr = REG32(base + 0x5cu);
        if (wr < ring_base || wr >= ring_base + ring_len) {
#if ODJI_RAW_STATS_TAIL
            wait_ticks += t - tprev;
            tprev = t;
#endif
            VTASK_DELAY(1);
            if (++stalls > 500u) break;
            continue;
        }
        uint32_t wr_off = (wr - ring_base) & ~63u;
        uint32_t avail = (wr_off >= rd_off) ? (wr_off - rd_off) : (ring_len - rd_off + wr_off);
        if (avail > (ring_len * 3u) / 4u) {
#if ODJI_RAW_STATS_TAIL
            skips++;
#endif
            rd_off = ((wr_off + ring_len - (ring_len / 4u)) % ring_len) & ~63u;
            avail  = ring_len / 4u;
        }
        uint32_t rem = total_out_bytes - out_sent;
        uint32_t need = rem < ODJI_USB_XFER_CHUNK ? rem : ODJI_USB_XFER_CHUNK;
        if (avail < need) {
#if ODJI_RAW_STATS_TAIL
            wait_ticks += t - tprev;
            tprev = t;
#endif
            if (avail < 16384u) VTASK_DELAY(1);
            if (++stalls > 2000u) break;
            continue;
        }
        stalls = 0u;
#if ODJI_RAW_STATS_TAIL
        slices++;
#endif

        /* Cap contiguous DMA slice at end of ring so zero-copy pointer never wraps */
        uint32_t contig = ring_len - rd_off;
        uint32_t chunk  = need;
        if (chunk > contig) chunk = contig;

        if (usb_send_all(dev, (const uint8_t *)(uintptr_t)(ring_base + rd_off), chunk) < 0) {
            break;
        }
        rd_off += chunk;
        if (rd_off >= ring_len) rd_off = 0u;
        out_sent += chunk;
#if ODJI_RAW_STATS_TAIL
        tprev = XTASK_GET_TICK();
#endif
    }
#if ODJI_RAW_STATS_TAIL
    uint32_t stats[4] = { XTASK_GET_TICK() - ts0, wait_ticks, slices, skips };
    if (out_sent == total_out_bytes)
        (void)usb_send_all(dev, (const uint8_t *)stats, sizeof(stats));
#endif
stop_raw:
    REG32(L1C_RXDFE_DUMP_CTL + 0x00u) = 0u;
    REG32(base + 0x38u) = 1u;
    __asm__ volatile("dsb sy\n\tisb sy\n\t" ::: "memory");
}

static int usb_send_all(void *dev, const uint8_t *src, uint32_t len)
{
    uint32_t sent = 0;
    uint32_t retries = 0;
    while (sent < len) {
        uint32_t chunk = len - sent;
        if (chunk > ODJI_USB_XFER_CHUNK) chunk = ODJI_USB_XFER_CHUNK;
        int n = DEV_WRITE(dev, 0, src + sent, chunk);
        if (n > 0) {
            sent += (uint32_t)n;
            retries = 0;
        } else {
            if (++retries > 500u) return -1;
            VTASK_DELAY(1);
        }
    }
    return (int)sent;
}

static void send_rsp(void *dev, uint32_t cmd, uint32_t status,
                     const void *payload, uint32_t len)
{
    struct odji_rsp hdr;
    hdr.magic  = ODJI_MAGIC;
    hdr.cmd    = cmd;
    hdr.status = status;
    hdr.len    = len;
    if (usb_send_all(dev, (const uint8_t *)&hdr, sizeof(hdr)) < 0) return;
    if (len > 0 && payload != NULL) {
        usb_send_all(dev, (const uint8_t *)payload, len);
    }
}

/* ===================== USB bulk-class pool (CMD_USB_POOL) ==================
 *
 * The stock CherryUSB f_bulk class moves one *pool element* per DMA transfer.
 * In ap_BLLK.bin V01.00.0900 (N3) the element is 0x800 bytes of payload in a
 * 0x83c-byte node, five of them:
 *
 *   usbd_bulk_init 0xa3cc   0xa454 movs r1,#5 / 0xa458 mov.w r0,#0x800
 *                           0xa45e strd r0,r1,[r4,#8]   ; cfg0 = 0x800 / 5
 *                           0xa462 strd r0,r1,[r4,#0x10] ; cfg1 = 0x800 / 5
 *   element_create 0x27bc6  malloc(size + 0x3c); elem+0 = node+0x3c (buf)
 *                           elem+8 = size (cap); elem+0xc = 0 (actual)
 *   pool_alloc     0x27cc0  mp+0x14 = element pointer array, mp+0x18 = count
 *   usbd_bulk_write 0xab80  n = min(elem->cap, remaining); memcpy; queue;
 *                           loop   -> one submission per 0x800 bytes
 *
 * So a 64 KiB DEV_WRITE is 32 submissions on EP 0x8b, each with its own
 * completion, ZLP and task wakeup.  That is the device-side cap measured at
 * ~30-32 MB/s for host depth >= 8 (findings/sdr/urb-pool.md §5), and it is
 * the same 31 MB/s the third-party stack reports for the stock pool before
 * widening it to 32 KiB (findings/sdr/tinkerglass-iq-transport.md §Q5).
 *
 * The two pool objects hang off the class at +0xb4 (from cfg0; device->host,
 * EP 0x98 = 0x8b) and +0xb0 (from cfg1; host->device, EP 0x9c).  Each pool is {ep@0, mp@4} and the
 * mp carries the pointer array, so all five elements are enumerable without
 * walking a free list.
 *
 * Everything below is read-only until CMD_USB_POOL a0=1 is sent with the magic
 * word, and that action only exists in an ODJI_USB_POOL_WIDEN=1 build.  Both
 * paths range-check every pointer before dereferencing it, and the widen
 * refuses unless the class still matches the stock (0x800, 5) shape.
 */
#define ODJI_POOL_MAGIC      0x0d1b0001u
#define ODJI_POOL_CFG0       0x08u   /* class+0x08: size, +0x0c: count       */
#define ODJI_POOL_CFG1       0x10u   /* class+0x10: size, +0x14: count       */
#define ODJI_POOL_RINGMASK   0x3cu   /* class+0x3c: byte-ring mask       */
#define ODJI_POOL_WPOOL      0xb4u   /* class+0xb4: device->host pool    */
#define ODJI_POOL_RPOOL      0xb0u   /* class+0xb0: host->device pool    */
#define ODJI_POOL_MP_ARR     0x14u   /* pool+4+0x14: element array       */
#define ODJI_POOL_MP_CNT     0x18u   /* pool+4+0x18: element count       */
#define ODJI_POOL_MP_FREE    0x10u   /* pool+4+0x10: free-element count  */
#define ODJI_POOL_E_BUF      0x00u   /* element+0x00: DMA buffer         */
#define ODJI_POOL_E_CAP      0x08u   /* element+0x08: DMA capacity       */
#define ODJI_POOL_STOCK_CAP  0x800u
#define ODJI_POOL_STOCK_N    5u
#define ODJI_POOL_NELEM      5u
#define ODJI_POOL_LO         0x61000000u  /* USBHEAP + LK SRAM (MPU R4)   */
#define ODJI_POOL_HI         0x61200000u

struct odji_pool_info {
    uint32_t opened;      /* DEV_OPEN_ID handle                            */
    uint32_t delta;       /* class = opened - delta, 0 when not identified  */
    uint32_t class_ptr;
    uint32_t cfg0_size, cfg0_count;     /* class+0x08 / +0x0c (dev->host) */
    uint32_t cfg1_size, cfg1_count;     /* class+0x10 / +0x14 (host->dev) */
    uint32_t ring_mask;   /* class+0x3c                                    */
    uint32_t wp_pool, wp_mp, wp_count, wp_array;
    uint32_t rp_pool, rp_count;
    uint32_t node_size;   /* build-time ODJI_USB_POOL_NODE                  */
    uint32_t can_widen;   /* 1 when this image has the widen action        */
    uint32_t widened;     /* 1 when the pool is currently widened          */
    uint32_t elem[ODJI_POOL_NELEM];
    uint32_t ebuf[ODJI_POOL_NELEM];
    uint32_t ecap[ODJI_POOL_NELEM];
};

#if ODJI_USB_POOL_WIDEN
/* Five replacement elements, one per pool slot.  Non-cacheable RAM (MPU R4,
 * TEX/C/B = 0), so the DWC3 sees the bytes without a clean and the ring
 * track's cacheable alias cannot alias it. */
static uint8_t  g_pool_buf[ODJI_POOL_NELEM][ODJI_USB_POOL_NODE]
                    __attribute__((aligned(64)));
static uint32_t g_pool_class;
static uint32_t g_pool_pool;
static uint32_t g_pool_array;
static uint32_t g_pool_elem[ODJI_POOL_NELEM];
static uint32_t g_pool_save_buf[ODJI_POOL_NELEM];
static uint32_t g_pool_save_cap[ODJI_POOL_NELEM];
static uint32_t g_pool_size;
static uint32_t g_pool_widened;
#endif

static int pool_ram(uint32_t a)
{
    return a >= ODJI_POOL_LO && a < ODJI_POOL_HI;
}

/* Enumerate the device->host pool of `classp` through the mp pointer array.
 * strict=1 additionally requires the stock 0x800 capacity on every element,
 * which is what identifies the class in the first place.  Returns the element
 * count or -1.  Every pointer is range-checked before it is dereferenced, so
 * a wrong candidate fails instead of faulting the AP. */
static __attribute__((noinline)) int pool_elems(uint32_t classp, int strict,
                      uint32_t *out_pool, uint32_t *out_mp, uint32_t *out_arr,
                      uint32_t *elem, uint32_t *buf, uint32_t *cap)
{
    if (!pool_ram(classp) || !pool_ram(classp + ODJI_POOL_WPOOL + 4u)) return -1;
    uint32_t pool = REG32(classp + ODJI_POOL_WPOOL);
    if (!pool_ram(pool) || !pool_ram(pool + 4u)) return -1;
    uint32_t mp = pool + 4u;
    if (!pool_ram(mp + ODJI_POOL_MP_CNT + 4u)) return -1;
    uint32_t n   = REG32(mp + ODJI_POOL_MP_CNT);
    uint32_t arr = REG32(mp + ODJI_POOL_MP_ARR);
    if (n != ODJI_POOL_STOCK_N) return -1;
    if (!pool_ram(arr) || !pool_ram(arr + 4u * n)) return -1;

    for (uint32_t i = 0; i < n; i++) {
        uint32_t e = REG32(arr + 4u * i);
        if (!pool_ram(e) || !pool_ram(e + ODJI_POOL_E_CAP + 4u)) return -1;
        uint32_t b = REG32(e + ODJI_POOL_E_BUF);
        uint32_t c = REG32(e + ODJI_POOL_E_CAP);
        if (!pool_ram(b)) return -1;
        if (strict ? (c != ODJI_POOL_STOCK_CAP)
                   : (c < 0x100u || c > 0x8000u)) return -1;
        if (elem) elem[i] = e;
        if (buf)  buf[i]  = b;
        if (cap)  cap[i]  = c;
    }
    if (out_pool) *out_pool = pool;
    if (out_mp)   *out_mp   = mp;
    if (out_arr)  *out_arr  = arr;
    return (int)n;
}

/* The dev handle is the class' embedded usbd_interface, so the class sits a
 * fixed distance behind it.  The stock class is identified by its two
 * (0x800, 5) config words *and* a live five-element pool, which no other
 * object in USBHEAP is going to satisfy. */
static __attribute__((noinline)) uint32_t pool_find_class(void *dev, uint32_t *out_delta)
{
    static const uint8_t kDelta[4] = { 0x1cu, 0x48u, 0x00u, 0x2cu };
    uint32_t d = (uint32_t)(uintptr_t)dev;
    if (!pool_ram(d)) return 0u;
    for (uint32_t i = 0; i < 4u; i++) {
        uint32_t c = d - kDelta[i];
        if (!pool_ram(c) || !pool_ram(c + ODJI_POOL_RINGMASK)) continue;
        if (REG32(c + ODJI_POOL_CFG0) != ODJI_POOL_STOCK_CAP) continue;
        if (REG32(c + ODJI_POOL_CFG0 + 4u) != ODJI_POOL_STOCK_N) continue;
        if (REG32(c + ODJI_POOL_CFG1) != ODJI_POOL_STOCK_CAP) continue;
        if (REG32(c + ODJI_POOL_CFG1 + 4u) != ODJI_POOL_STOCK_N) continue;
        if (pool_elems(c, 1, NULL, NULL, NULL, NULL, NULL, NULL) !=
            (int)ODJI_POOL_STOCK_N) continue;
        if (out_delta) *out_delta = kDelta[i];
        return c;
    }
    return 0u;
}

/* Is the class we widened still the same object with the same elements?
 *
 * The stock class creates its elements once and usbd_bulk_start reuses an
 * existing pool (0xa95c: `ldr r0,[r4,#0xb4]` / `cbz` / reuse), so a bus reset,
 * replug or re-enumeration does NOT re-create them and this stays true.  It is
 * checked anyway because the start error path (0xa9ca) does destroy the pool,
 * and because a later firmware could add a class deinit: writing a stale
 * element array would be a use-after-free, not a failed bench. */
#if ODJI_USB_POOL_WIDEN
static int pool_ident_ok(void)
{
    if (!g_pool_widened || !g_pool_class) return 0;
    if (!pool_ram(g_pool_class) || !pool_ram(g_pool_pool) || !pool_ram(g_pool_array))
        return 0;
    if (REG32(g_pool_class + ODJI_POOL_WPOOL) != g_pool_pool) return 0;
    if (REG32(g_pool_pool + 4u + ODJI_POOL_MP_ARR) != g_pool_array) return 0;
    for (uint32_t i = 0; i < ODJI_POOL_NELEM; i++) {
        if (REG32(g_pool_array + 4u * i) != g_pool_elem[i]) return 0;
        /* Still *our* widen, not a stock element that landed on the same
         * address after a re-create (which would make the saved buf stale). */
        if (REG32(g_pool_elem[i] + ODJI_POOL_E_BUF) !=
            (uint32_t)(uintptr_t)g_pool_buf[i]) return 0;
        if (REG32(g_pool_elem[i] + ODJI_POOL_E_CAP) != g_pool_size) return 0;
    }
    return 1;
}
#endif

static __attribute__((noinline)) void pool_report(void *dev, struct odji_pool_info *info)
{
    for (uint32_t i = 0; i < sizeof(*info) / 4u; i++) ((uint32_t *)info)[i] = 0u;
    info->opened     = (uint32_t)(uintptr_t)dev;
    info->node_size  = ODJI_USB_POOL_NODE;
    info->can_widen  = ODJI_USB_POOL_WIDEN;
#if ODJI_USB_POOL_WIDEN
    info->widened    = g_pool_widened;
#endif
    uint32_t delta = 0u;
    uint32_t classp = 0u;
#if ODJI_USB_POOL_WIDEN
    /* After a widen the stock-shape check no longer holds (cap is no longer
     * 0x800), so re-use the class the widen validated -- but only while it is
     * still that class with those elements.  A torn-down class drops the
     * record here (widened=2) so a later revert cannot write stale pointers. */
    if (g_pool_widened == 1u) {
        if (pool_ident_ok()) {
            classp = g_pool_class;
            delta  = (uint32_t)(uintptr_t)dev - classp;
        } else {
            g_pool_widened = 2u;
        }
    }
#endif
    if (!classp) classp = pool_find_class(dev, &delta);
    if (!classp) return;

    info->delta     = delta;
    info->class_ptr = classp;
    info->cfg0_size  = REG32(classp + ODJI_POOL_CFG0);
    info->cfg0_count = REG32(classp + ODJI_POOL_CFG0 + 4u);
    info->cfg1_size  = REG32(classp + ODJI_POOL_CFG1);
    info->cfg1_count = REG32(classp + ODJI_POOL_CFG1 + 4u);
    info->ring_mask = REG32(classp + ODJI_POOL_RINGMASK);
    info->rp_pool   = REG32(classp + ODJI_POOL_RPOOL);

    /* The write pool is already validated by pool_find_class(). */
    pool_elems(classp, 0, &info->wp_pool, &info->wp_mp, &info->wp_array,
               info->elem, info->ebuf, info->ecap);
    int n = pool_elems(classp, 0, NULL, NULL, NULL, NULL, NULL, NULL);
    info->wp_count = (n > 0) ? (uint32_t)n : 0u;
    /* The read pool has its own (identical) mp; report its count only. */
    uint32_t rp = info->rp_pool;
    if (pool_ram(rp) && pool_ram(rp + 4u + ODJI_POOL_MP_CNT + 4u)) {
        info->rp_count = REG32(rp + 4u + ODJI_POOL_MP_CNT);
    }
}

/* Widen (or restore) the device->host pool.  Returns a status code:
 *   0 ok, 1 not built, 2 shape mismatch, 3 bad magic, 5 nothing to revert,
 *   6 unsupported element size, 7 already widened, 8 endpoint busy
 *   (fewer than five elements parked, i.e. a transfer is armed), 9 the class
 *   was torn down since the widen, so the record is dropped and nothing is
 *   written. */
static int pool_widen(void *dev, uint32_t size, uint32_t magic)
{
#if ODJI_USB_POOL_WIDEN
    if (magic != ODJI_POOL_MAGIC) return 3;
    /* Any 512-byte-aligned size up to the built-in slot works; the slot is
     * ODJI_USB_POOL_NODE (16384 by default) so 8192 and 16384 are both real
     * experiments in the default widen build.  Larger needs a rebuild. */
    if (size < 0x1000u || size > ODJI_USB_POOL_NODE || (size & 0x1ffu)) return 6;
    if (g_pool_widened == 1u) {
        if (pool_ident_ok()) return 7;
        g_pool_widened = 2u;          /* class changed; widen the new one */
    }

    uint32_t classp = pool_find_class(dev, NULL);
    if (!classp) return 2;
    uint32_t elem[ODJI_POOL_NELEM], buf[ODJI_POOL_NELEM], cap[ODJI_POOL_NELEM];
    uint32_t mp = 0u, arr = 0u, pool = 0u;
    if (pool_elems(classp, 0, &pool, &mp, &arr, elem, buf, cap) !=
        (int)ODJI_POOL_NELEM) return 2;
    /* Only touch the descriptors when all five elements are parked in the
     * mailbox: rewriting buf/cap under an armed transfer would hand the
     * completion callback a different buffer than the TRB describes. */
    if (REG32(mp + ODJI_POOL_MP_FREE) != ODJI_POOL_NELEM) return 8;

    g_pool_class = classp;
    g_pool_pool  = pool;
    g_pool_array = arr;
    g_pool_size  = size;
    for (uint32_t i = 0; i < ODJI_POOL_NELEM; i++) {
        g_pool_elem[i]     = elem[i];
        g_pool_save_buf[i] = buf[i];
        g_pool_save_cap[i] = cap[i];
    }
    __asm__ volatile("dsb sy\n\tisb sy\n\t" ::: "memory");
    for (uint32_t i = 0; i < ODJI_POOL_NELEM; i++) {
        REG32(elem[i] + ODJI_POOL_E_BUF) = (uint32_t)(uintptr_t)g_pool_buf[i];
        REG32(elem[i] + ODJI_POOL_E_CAP) = size;
    }
    __asm__ volatile("dsb sy\n\tisb sy\n\t" ::: "memory");
    g_pool_widened = 1u;
    return 0;
#else
    (void)dev; (void)size; (void)magic;
    return 1;
#endif
}

static int pool_revert(void)
{
#if ODJI_USB_POOL_WIDEN
    if (g_pool_widened != 1u) return 5;
    if (!pool_ident_ok()) { g_pool_widened = 2u; return 9; }
    __asm__ volatile("dsb sy\n\tisb sy\n\t" ::: "memory");
    for (uint32_t i = 0; i < ODJI_POOL_NELEM; i++) {
        REG32(g_pool_elem[i] + ODJI_POOL_E_BUF) = g_pool_save_buf[i];
        REG32(g_pool_elem[i] + ODJI_POOL_E_CAP) = g_pool_save_cap[i];
    }
    __asm__ volatile("dsb sy\n\tisb sy\n\t" ::: "memory");
    g_pool_widened = 0u;
    return 0;
#else
    return 1;
#endif
}

/* Trigger Hardware I/Q Dump Engine (via live base *(0x71201ddc)) + L1C RXDFE_DUMP_CTRL
 * (0x71202e64) into SHARERAM 0x731d8000.
 *
 * Live-verified on DJI Goggles N3 (01.00.0900):
 *  - RXDFE post-filter (30.72 MSPS/ant, DC-removed): cfg = 0x00103100, tap = 1
 *  - RXDFE raw ADC     (61.44 MSPS/ant):             cfg = 0x00123100, tap = 0
 *  - ant_mask (a2): 0x0c = ANT2+ANT3 (2x2 MIMO, 245,760 B/ms @ tap=1),
 *                   0x04 = ANT2 only (122,880 B/ms @ tap=1),
 *                   0x08 = ANT3 only (122,880 B/ms @ tap=1)
 *  - sf_count (a3): subframe count to capture (0 = auto from len, 0xffff = continuous)
 */
static uint32_t run_iq_capture(uint32_t cfg, uint32_t len, uint32_t ant_mask, uint32_t sf_count,
                               uint32_t timeout_ms, uint32_t *out_st)
{
    uint32_t base = get_live_dump_base();
    if (cfg == 0u)      cfg      = 0x00103100u; /* RXDFE post-filter (30.72 MSPS, DC-removed) */
    if (len == 0u)      len      = 0x00078000u; /* 491,520 B = 2 ms x 2 antennas @ 30.72 MSPS */
    if (len > IQ_CAPTURE_MAX) len   = IQ_CAPTURE_MAX;
    if (ant_mask == 0u) ant_mask = 0x0cu;       /* ANT2 + ANT3 (N3 active 2x2 MIMO chains) */
    if (sf_count == 0u) sf_count = 0xffffu;
    if (timeout_ms == 0u) timeout_ms = 250u;

    uint32_t tap = ((cfg & 0x00020000u) == 0u) ? 1u : 0u; /* bit17=0 -> post-filter, bit17=1 -> raw ADC */

    /* 1. Stop any previous RXDFE dump and release latched stop bit (+0x38) */
    REG32(L1C_RXDFE_DUMP_CTL + 0x00u) = 0u;
    REG32(base + 0x38u) = 1u;
    __asm__ volatile("dsb sy\n\tisb sy\n\t" ::: "memory");
    REG32(base + 0x38u) = 0u;

    /* 2. Arm Channel 1 hardware DMA ring (keep Channel 0 +0x08/+0x14/+0x18 untouched!) */
    REG32(base + 0x20u) = 0x55aau;
    REG32(base + 0x24u) = cfg;
    REG32(base + 0x28u) = len;
    REG32(base + 0x2cu) = IQ_CAPTURE_DST;
    (void)REG32(base + 0x5cu);
    REG32(base + 0x5cu) = 0u;
    REG32(base + 0x30u) = 1u;
    __asm__ volatile("isb sy\n\tdsb sy\n\t" ::: "memory");
    REG32(base + 0x30u) = 0u;

    /* 3. Enable L1C RXDFE_DUMP_CTRL so L1C sets descriptor +0x9c bit 5 on active RXDFE2/3 */
    REG32(L1C_RXDFE_DUMP_CTL + 0x04u) = 0u;
    REG32(L1C_RXDFE_DUMP_CTL + 0x08u) = (sf_count & 0xffffu);
    REG32(L1C_RXDFE_DUMP_CTL + 0x0cu) = 0u;
    REG32(L1C_RXDFE_DUMP_CTL + 0x10u) = 0u; /* countdown=0, dumped_sf=0 */
    REG32(L1C_RXDFE_DUMP_CTL + 0x14u) = 0u;
    REG32(L1C_RXDFE_DUMP_CTL + 0x20u) = 0u;
    __asm__ volatile("dsb sy\n\t" ::: "memory");
    REG32(L1C_RXDFE_DUMP_CTL + 0x00u) = 1u | (tap << 8) | ((ant_mask & 0xffu) << 16);

    /* 4. Wait until hardware DMA fills full len (wrap or end) or sf_count completes & settles */
    uint32_t st = 0u;
    uint32_t prev_st = 0u;
    uint32_t wrapped = 0u;
    uint32_t settle = 0u;
    /* The dump engine can sit on 0 through the whole dead phase; without this
     * the loop burns the full timeout and the caller ships stale bytes.  Allow
     * 60 ms for the first sample, then abort after 15 ms with no progress. */
    uint32_t last_move = 0u;
    uint32_t stalled = 0u;
    uint32_t moved = 0u;
    for (uint32_t t = 0; t < timeout_ms; t++) {
        st = REG32(base + 0x5cu);
        if (st >= IQ_CAPTURE_DST) {
            if (prev_st > st) {
                wrapped = 1u;
                break;
            }
            if (st >= IQ_CAPTURE_DST + len) break;
            if (sf_count != 0xffffu) {
                uint32_t done_sf = (REG32(L1C_RXDFE_DUMP_CTL + 0x10u) >> 16) & 0xffu;
                if (done_sf >= sf_count && st > IQ_CAPTURE_DST) {
                    if (st == prev_st) {
                        if (++settle >= 3u) break;
                    } else {
                        settle = 0u;
                    }
                }
            }
            prev_st = st;
        }
        if (st != last_move) {
            last_move = st;
            stalled = 0u;
            if (st > IQ_CAPTURE_DST) moved = 1u;
        } else if (++stalled >= (moved ? 15u : 60u)) {
            break;
        }
        VTASK_DELAY(1);
    }

    /* 5. Clean freeze so SHARERAM snapshot is 100% coherent during USB3 readout */
    REG32(L1C_RXDFE_DUMP_CTL + 0x00u) = 0u;
    REG32(base + 0x38u) = 1u;
    __asm__ volatile("dsb sy\n\tisb sy\n\t" ::: "memory");

    if (out_st) *out_st = wrapped ? (st | 1u) : st;
    /* Report what actually landed, not what was asked for: a dead window must
     * not make the host demodulate the previous capture.  Whole 8-byte pairs. */
    uint32_t filled = wrapped ? len
                    : (st >= IQ_CAPTURE_DST) ? (st - IQ_CAPTURE_DST) : 0u;
    if (filled > len) filled = len;
    return filled & ~7u;
}

static void odji_sdr_task(void *arg)
{
    (void)arg;
    VTASK_DELAY(1500);
    AP_LOG(4, "[ODJI-AP] task online tick=%u, locating usb0bulk10...\r\n", XTASK_GET_TICK());

    void *dev = NULL;
    for (int i = 0; i < 50 && !dev; i++) {
        dev = DEV_FIND_NAME("usb0bulk10");
        if (!dev) VTASK_DELAY(200);
    }
    if (!dev) {
        AP_LOG(4, "[ODJI-AP] usb0bulk10 not found!\r\n");
        for (;;) VTASK_DELAY(1000);
    }

    uint32_t dev_id = *(uint32_t *)((uint8_t *)dev + 12);
    void *opened = DEV_OPEN_ID(dev_id, 3u);
    if (!opened) {
        AP_LOG(4, "[ODJI-AP] usb0bulk10 open FAILED id=0x%08x\r\n", dev_id);
        for (;;) VTASK_DELAY(1000);
    }
    AP_LOG(4, "[ODJI-AP] usb0bulk10 OPEN OK! dev=%p id=0x%08x base=0x%08x\r\n",
           opened, dev_id, get_live_dump_base());

    for (;;) {
        int n = DEV_READ(opened, 0, g_rx_buf, sizeof(g_rx_buf));
        if (n < 0) {
            VTASK_DELAY(20);
            continue;
        }
        if (n < (int)sizeof(struct odji_req)) {
            continue;
        }

        const struct odji_req *req = (const struct odji_req *)g_rx_buf;
        if (req->magic != ODJI_MAGIC) {
            continue;
        }

        switch (req->cmd) {
        case CMD_PING: {
            uint32_t base = get_live_dump_base();
            uint32_t info[8];
            info[0] = XTASK_GET_TICK();
            info[1] = REG32(base + 0x00u);
            info[2] = REG32(base + 0x24u);
            info[3] = REG32(base + 0x2cu);
            info[4] = REG32(0x52040000u);
            info[5] = REG32(0x5200c000u);
            info[6] = base;
            info[7] = REG32(0x731b6850u); /* verify MPU R12 SHARERAM read! */
            send_rsp(opened, CMD_PING, 0u, info, sizeof(info));
            break;
        }
        case CMD_R32: {
            uint32_t addr  = req->a0 & ~3u;
            uint32_t count = req->a1;
            if (count == 0u) count = 1u;
            if (count > 512u) count = 512u;
            for (uint32_t i = 0; i < count; i++) {
                g_mmio_buf[i] = REG32(addr + i * 4u);
            }
            send_rsp(opened, CMD_R32, 0u, g_mmio_buf, count * 4u);
            break;
        }
        case CMD_W32: {
            uint32_t addr = req->a0 & ~3u;
            if (is_write_forbidden(addr)) {
                uint32_t err = 0xe0000001u;
                send_rsp(opened, CMD_W32, 0xe0000001u, &err, 4u);
                break;
            }
            REG32(addr) = req->a1;
            uint32_t rb = REG32(addr);
            send_rsp(opened, CMD_W32, 0u, &rb, 4u);
            break;
        }
        case CMD_READ_MEM: {
            uint32_t addr = req->a0;
            uint32_t len  = req->a1;
            if (len > IQ_DUMP_MAX) len = IQ_DUMP_MAX;
            send_rsp(opened, CMD_READ_MEM, 0u, (const void *)(uintptr_t)addr, len);
            break;
        }
        case CMD_IQ_CAPTURE_ALIGN: {
            /* Bench only, bw=4. Scan a stopped snapshot, never the live ring. */
            uint32_t win = req->a0, ant = req->a1, lane = req->a3;
            int32_t offset = (int32_t)req->a2;
            if (!win || (win & 7u) || win > 0x1e0000u || lane > 1u ||
                (ant != 4u && ant != 8u && ant != 12u)) {
                send_rsp(opened, CMD_IQ_CAPTURE_ALIGN, 3u, NULL, 0u);
                break;
            }
            uint32_t st = 0, start = 0;
            uint32_t len = run_iq_capture(0x00103100u, 0x1e0000u, ant, 0xffffu, 500u, &st);
            const uint8_t *ring = (const uint8_t *)(uintptr_t)IQ_CAPTURE_DST;
            uint32_t rc = len < 8u ? 2u : (uint32_t)fm_sync_window((const volatile uint32_t *)ring,
                len / 8u, iq_wrap_offset(st, len) / 8u, lane, win / 8u, offset, &start);
            if (rc) {
                send_rsp(opened, CMD_IQ_CAPTURE_ALIGN, rc, NULL, 0u);
                break;
            }
            uint32_t at = start * 8u;
            uint32_t first = win < len - at ? win : len - at;
            struct odji_rsp hdr = { ODJI_MAGIC, CMD_IQ_CAPTURE_ALIGN, 0u, win };
            if (usb_send_all(opened, (const uint8_t *)&hdr, sizeof(hdr)) < 0) break;
            if (usb_send_all(opened, ring + at, first) < 0) break;
            if (first < win) usb_send_all(opened, ring, win - first);
            break;
        }
        case CMD_IQ_CAPTURE: {
            uint32_t st = 0u;
            uint32_t cap_len = run_iq_capture(req->a0, req->a1, req->a2, req->a3, 500u, &st);
            send_rsp(opened, CMD_IQ_CAPTURE, st, (const void *)(uintptr_t)IQ_CAPTURE_DST, cap_len);
            break;
        }
        case CMD_BENCH_TX: {
            /* Stream a0 total bytes in <=1 MiB chunks strictly inside IQ_DUMP_DST..+IQ_DUMP_MAX (adv25 F4) */
            uint32_t total = req->a0 ? req->a0 : 0x00400000u;
            uint32_t src   = req->a1 ? req->a1 : IQ_DUMP_DST;
            uint32_t t0 = XTASK_GET_TICK();
            (void)t0;
            struct odji_rsp hdr = { ODJI_MAGIC, CMD_BENCH_TX, t0, total };
            usb_send_all(opened, (const uint8_t *)&hdr, sizeof(hdr));
            uint32_t rem = total;
            while (rem > 0u) {
                uint32_t blk = rem > 0x00100000u ? 0x00100000u : rem;
                if (usb_send_all(opened, (const uint8_t *)(uintptr_t)src, blk) < 0) break;
                rem -= blk;
            }
            break;
        }
        case CMD_IQ_ARM_ONLY: {
            uint32_t st = 0u;
            uint32_t base = get_live_dump_base();
            uint32_t cap_len = run_iq_capture(req->a0, req->a1, req->a2, req->a3, 250u, &st);
            uint32_t res[8];
            res[0] = st;
            res[1] = cap_len;
            res[2] = REG32(base + 0x5cu);
            res[3] = REG32(base + 0x24u);
            res[4] = REG32(IQ_CAPTURE_DST + 0u);
            res[5] = REG32(IQ_CAPTURE_DST + 4u);
            res[6] = REG32(IQ_CAPTURE_DST + 8u);
            res[7] = REG32(IQ_CAPTURE_DST + 12u);
            send_rsp(opened, CMD_IQ_ARM_ONLY, st, res, sizeof(res));
            break;
        }
        case CMD_W32_BATCH: {
            uint32_t pairs = req->a0;
            if (pairs > 64u) pairs = 64u;
            const uint32_t *kv = (const uint32_t *)(g_rx_buf + sizeof(struct odji_req));
            uint32_t ok = 0u;
            for (uint32_t i = 0; i < pairs; i++) {
                uint32_t a = kv[i * 2u] & ~3u;
                if (is_write_forbidden(a)) continue;
                REG32(a) = kv[i * 2u + 1u];
                ok++;
            }
            send_rsp(opened, CMD_W32_BATCH, ok, NULL, 0u);
            break;
        }
        case CMD_TUNE_5G: {
            uint32_t nf = req->a0 & 0xffffu;
            if (!is_valid_n3_5g_nf(nf)) {
                uint32_t err = 0xe0000002u;
                send_rsp(opened, CMD_TUNE_5G, err, &err, 4u);
                break;
            }
            uint32_t ms = 0u;
            uint32_t cur = tune_5g_sync(nf, &ms);
            uint32_t res[2] = { cur, ms };
            send_rsp(opened, CMD_TUNE_5G, (cur == nf) ? 0u : 0xe0000003u, res, sizeof(res));
            break;
        }
        case CMD_SET_BW: {
            uint32_t bw = req->a0 & 0xffffu;
            if (bw != 4u && bw != 5u) {
                uint32_t err = 0xe0000004u;
                send_rsp(opened, CMD_SET_BW, err, &err, 4u);
                break;
            }
            uint32_t rb = set_bw_code(bw);
            send_rsp(opened, CMD_SET_BW, 0u, &rb, 4u);
            break;
        }
        case CMD_SET_BW_EX: {
            /* Magic-gated bandwidth change for bw=3 (7.68 MSPS).  The stock
             * guard on CMD_SET_BW stays {4,5}; this path stops the dump first
             * because a bw change alters the subframe size. */
            uint32_t bw = req->a0 & 0xffffu;
            if (req->a1 != 0x0D1B0003u || bw < 3u || bw > 5u) {
                uint32_t err = 0xe0000004u;
                send_rsp(opened, CMD_SET_BW_EX, err, &err, 4u);
                break;
            }
            uint32_t base = get_live_dump_base();
            REG32(L1C_RXDFE_DUMP_CTL + 0x00u) = 0u;
            REG32(base + 0x38u) = 1u;
            __asm__ volatile("dsb sy\n\tisb sy\n\t" ::: "memory");
            REG32(base + 0x38u) = 0u;
            uint32_t rb = set_bw_code(bw);
            send_rsp(opened, CMD_SET_BW_EX, 0u, &rb, 4u);
            break;
        }
        case CMD_SCAN_CH: {
            /* Fast on-die channel power scan: tune nf (a0) -> capture 2 ms -> compute ANT2 & ANT3 RMS/Peak */
            uint32_t nf = req->a0 & 0xffffu;
            if (!is_valid_n3_5g_nf(nf)) {
                uint32_t err = 0xe0000002u;
                send_rsp(opened, CMD_SCAN_CH, err, &err, 4u);
                break;
            }
            uint32_t lock_ms = 0u;
            uint32_t cur = tune_5g_sync(nf, &lock_ms);
            uint32_t cap_len = req->a1 ? req->a1 : 0x0003c000u; /* 2 ms @ 10 MHz (or 1 ms @ 20 MHz) */
            if (cap_len > 0x000f0000u) cap_len = 0x000f0000u;
            uint32_t st = 0u;
            /* Use the length the engine actually filled; a dead window returns 0
             * instead of making the RMS fall back to the previous capture. */
            uint32_t valid = run_iq_capture(0x00103100u, cap_len, 0x0cu, 2u, 80u, &st);
            if (valid > cap_len) valid = cap_len;
            uint32_t nsamp = valid / 8u;
            /* Pass 1: mean DC (32-bit safe for up to 16384 samples) */
            if (nsamp > 16384u) nsamp = 16384u;
            int32_t sum_i2 = 0, sum_q2 = 0, sum_i3 = 0, sum_q3 = 0;
            const volatile uint32_t *p = (const volatile uint32_t *)(uintptr_t)IQ_CAPTURE_DST;
            for (uint32_t k = 0; k < nsamp; k++) {
                uint32_t w2 = p[2u * k];
                uint32_t w3 = p[2u * k + 1u];
                sum_i2 += (int16_t)(w2 & 0xffffu);
                sum_q2 += (int16_t)(w2 >> 16);
                sum_i3 += (int16_t)(w3 & 0xffffu);
                sum_q3 += (int16_t)(w3 >> 16);
            }
            int32_t mi2 = nsamp ? (sum_i2 / (int32_t)nsamp) : 0;
            int32_t mq2 = nsamp ? (sum_q2 / (int32_t)nsamp) : 0;
            int32_t mi3 = nsamp ? (sum_i3 / (int32_t)nsamp) : 0;
            int32_t mq3 = nsamp ? (sum_q3 / (int32_t)nsamp) : 0;
            /* Pass 2: AC power + peak (32-bit scaled to avoid libgcc uldivmod) */
            uint32_t acc2_hi = 0, acc3_hi = 0;
            uint32_t pk2 = 0, pk3 = 0;
            for (uint32_t k = 0; k < nsamp; k++) {
                uint32_t w2 = p[2u * k];
                uint32_t w3 = p[2u * k + 1u];
                int32_t di2 = (int16_t)(w2 & 0xffffu) - mi2;
                int32_t dq2 = (int16_t)(w2 >> 16)     - mq2;
                int32_t di3 = (int16_t)(w3 & 0xffffu) - mi3;
                int32_t dq3 = (int16_t)(w3 >> 16)     - mq3;
                uint32_t e2 = (uint32_t)(di2 * di2 + dq2 * dq2);
                uint32_t e3 = (uint32_t)(di3 * di3 + dq3 * dq3);
                acc2_hi += (e2 + 8u) >> 4; /* scaled by 1/16 -> fits easily in u32 */
                acc3_hi += (e3 + 8u) >> 4;
                if (e2 > pk2) pk2 = e2;
                if (e3 > pk3) pk3 = e3;
            }
            /* rms_x100 = sqrt((mean_e) * 10000) = 4 * sqrt((acc_hi * 10000) / nsamp) */
            uint32_t m2 = nsamp ? ((acc2_hi / nsamp) * 10000u + ((acc2_hi % nsamp) * 10000u) / nsamp) : 0u;
            uint32_t m3 = nsamp ? ((acc3_hi / nsamp) * 10000u + ((acc3_hi % nsamp) * 10000u) / nsamp) : 0u;
            uint32_t rms2_x100 = 4u * isqrt32(m2);
            uint32_t rms3_x100 = 4u * isqrt32(m3);
            uint32_t res[8] = {
                cur, lock_ms, nsamp, st,
                rms2_x100, isqrt32(pk2),
                rms3_x100, isqrt32(pk3)
            };
            send_rsp(opened, CMD_SCAN_CH, (cur == nf) ? 0u : 0xe0000003u, res, sizeof(res));
            break;
        }
        case CMD_IQ_STREAM_I8: {
            run_iq_stream_i8(opened, req->a0, req->a1, req->a2, req->a3);
            break;
        }
        case CMD_IQ_STREAM_RAW: {
            run_iq_stream_raw(opened, req->a0, req->a1, req->a2, req->a3);
            break;
        }
        case CMD_RESTORE_DIGITAL: {
#if ODJI_M7_DCACHE
            /* Safety net: if a packed command was cut short, make sure the window and
             * the cache are back to stock before the digital path resumes. */
            m7c_off(&g_m7c_hw);
#endif
            restore_digital_stock();
            uint32_t ok = REG32(L1C_SCAN_BW);
            send_rsp(opened, CMD_RESTORE_DIGITAL, 0u, &ok, 4u);
            break;
        }
        case CMD_IQ_DEMOD_S8: {
            run_iq_demod_s8(opened, req->a0, req->a1, req->a2, req->a3);
            break;
        }
        case CMD_SEARCH_HOLD: {
            uint32_t res[4];
            res[0] = res[1] = res[2] = res[3] = 0u;
            uint32_t st = search_hold_apply(req->a0, req->a1, res);
            send_rsp(opened, CMD_SEARCH_HOLD, st, res, sizeof(res));
            break;
        }
        case CMD_SET_GAIN: {
            uint32_t res[4];
            res[0] = res[1] = res[2] = res[3] = 0u;
            uint32_t st = gain_dc_apply(req->a0, req->a1, res);
            send_rsp(opened, CMD_SET_GAIN, st, res, sizeof(res));
            break;
        }
        case CMD_USB_POOL: {
            /* Bulk-class pool: report (read-only), widen, revert.
             * See the block comment above pool_report(). */
            struct odji_pool_info info;
            uint32_t st = 0u;
            if (req->a0 == 1u)      st = (uint32_t)pool_widen(opened, req->a1, req->a2);
            else if (req->a0 == 2u) st = (uint32_t)pool_revert();
            else if (req->a0 != 0u) st = 4u;
            if (st == 4u) {
                send_rsp(opened, CMD_USB_POOL, st, NULL, 0u);
            } else {
                pool_report(opened, &info);
                send_rsp(opened, CMD_USB_POOL, st, &info, sizeof(info));
            }
            break;
        }
        case CMD_FM_FE_BENCH: {
            /* On-die fm_fe_m7 benchmark (poc-backlog 1.2).  Reads the live
             * SHARERAM I/Q buffer (content-agnostic: zero buffer is a valid
             * timing run), times the front-end with the DWT cycle counter
             * and returns cycles/samples so the host can derive the
             * real-time ceiling.  No radio state is touched. */
            uint32_t iters = req->a0 ? req->a0 : 4u;
            uint32_t nsamp = req->a1 ? req->a1 : 16384u;
            uint32_t mode  = req->a2;               /* 0=in-place, 2=copy-only, 3=process-copy */
            if (iters > 1024u) iters = 1024u;
            if (nsamp > 262144u) nsamp = 262144u;   /* 1 MiB of the 1.95 MiB buffer */

            REG32(0xe000edfcu) |= (1u << 24);       /* DEMCR: TRCENA */
            REG32(0xe0001000u) |= 1u;               /* DWT_CTRL: CYCCNTENA */

            uint32_t t0 = XTASK_GET_TICK();
            (void)t0;

            fm_fe_m7_t fe;
            fe.sample_rate_hz = 15360000u;
            fe.dev_hz         = 4000000u;
            fe.lpf_hz         = 2000000u;
            fe.invert_fm      = 0;
            fm_fe_m7_init(&fe);

            const int16_t *src = (const int16_t *)(uintptr_t)IQ_DUMP_DST;
            uint32_t c0 = REG32(0xe0001004u);
            if (mode == 2u) {
                /* copy-only: measures the strongly-ordered SHARERAM read floor */
                for (uint32_t it = 0; it < iters; it++) {
                    const volatile uint16_t *src16 = (const volatile uint16_t *)(uintptr_t)IQ_DUMP_DST;
                    uint32_t left = nsamp, off = 0;
                    while (left) {
                        uint32_t chunk = left > 8192u ? 8192u : left;
                        for (uint32_t k = 0; k < chunk * 2u; k++)
                            g_fe_copy_buf[k] = src16[off * 2u + k];
                        off += chunk; left -= chunk;
                    }
                }
            } else if (mode == 3u) {
                /* process-from-copy: cached processing cost without device reads */
                const volatile uint16_t *src16 = (const volatile uint16_t *)(uintptr_t)IQ_DUMP_DST;
                for (uint32_t k = 0; k < 8192u * 2u; k++) g_fe_copy_buf[k] = src16[k];
                uint32_t left = nsamp > 8192u ? 8192u : nsamp;
                for (uint32_t it = 0; it < iters; it++) {
                    fm_fe_m7_run(&fe, (const int16_t *)g_fe_copy_buf, left, NULL, NULL);
                }
            } else {
                for (uint32_t it = 0; it < iters; it++) {
                    fm_fe_m7_run(&fe, src, nsamp, NULL, NULL);
                }
            }
            uint32_t c1 = REG32(0xe0001004u);
            uint32_t t1 = XTASK_GET_TICK();

            struct {
                uint32_t samples;
                uint32_t iterations;
                uint32_t cycles;
                uint32_t tick_ms;     /* cycles/tick_ms = AP core clock */
                uint32_t mode;
                uint32_t sync_edges;
                int32_t  last_cvbs;   /* final LPF state, sanity */
            } rep;
            rep.samples    = nsamp;
            rep.iterations = iters;
            rep.cycles     = c1 - c0;
            rep.mode       = mode;
            rep.tick_ms    = (t1 > t0) ? (t1 - t0) : 1u;
            rep.mode       = mode;
            rep.sync_edges = fe.sync_edges;
            rep.last_cvbs  = fe.lpf_y;
            send_rsp(opened, CMD_FM_FE_BENCH, 0u, &rep, sizeof(rep));
            break;
        }
        default:
            send_rsp(opened, req->cmd, 0xdead0001u, NULL, 0u);
            break;
        }
    }
}

__attribute__((section(".text.entry")))
int odji_omc_hook(void)
{
    /* Map SHARERAM 0x73000000..0x733fffff RW via unused MPU region R12 */
    map_shareram_mpu_r12();

    /* Zero .bss in already-RW former LK SRAM (0x61180000, MPU R4) */
    extern uint32_t __bss_start, __bss_end;
    for (uint32_t *p = &__bss_start; p < &__bss_end; p++) {
        *p = 0u;
    }

    int ret = STOCK_OMC_INIT();

    struct kal_task_attr attr;
    attr.name       = "odji_sdr";
    attr.stack_buf  = NULL;
    attr.stack_size = 0x1000u;
    attr.priority   = 0x1au;
    attr.flags      = 0u;
    attr.entry      = odji_sdr_task;
    attr.arg        = NULL;
    attr.rsv[0]     = 0u;
    attr.rsv[1]     = 0u;
    attr.rsv[2]     = 0u;

    int rc = KAL_TASK_CREATE(&g_task_handle, &attr);
    AP_LOG(4, "[ODJI-AP] omc_hook ret=%d task_rc=%d handle=%p\r\n", ret, rc, g_task_handle);
    return ret;
}
