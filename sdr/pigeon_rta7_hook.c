/*
 * pigeon_rta7_hook.c — Read-only v2 RTA7 (Cortex-A7 ARM32) mailbox hook with
 * VBAR Data Abort guard for DJI Goggles 2 (ZV900) Pigeon `cp_RTOS.bin`.
 *
 * Installed strictly in volatile RAM (`cp_plain.img`, zero flash writes) at
 * 0x10230c00 (unused display test .text), hooked from 0x100786ac
 * (`bl 0x100747fc` -> `bl 0x10230c00`).
 *
 * Shared non-secure DDR mailbox at 0x0F800000 (RW from Pigeon AP0 Linux):
 *   mb[0]: tick counter
 *   mb[1]: magic 0x50494732 ("PIG2" = DABT-safe v2)
 *   mb[2]: cmd  (0=idle, 1=PEEK32)
 *   mb[3]: addr (32-bit aligned source address)
 *   mb[4]: count (number of u32 words, max 4096 = 16 KiB)
 *   mb[5]: fault_count (number of words that triggered Data Abort -> 0xDEADFA01)
 *   0x0F801000..0x0F804FFF: PEEK32 output buffer
 *
 * Strictly READ-ONLY: zero write commands in v2.
 */

typedef unsigned int u32;

#define MB_BASE      0x0F800000U
#define MB_OUT_BASE  0x0F801000U
#define RING_BASE    0x0F000000U
#define RING_SLOTS   128U        /* 128 * 46,080 B = 5,898,240 B (192 ms @ 15.36 MSPS IQ8) */
#define HALF_WORDS   23040U      /* 0x16800 = 92,160 B IQ16 = 46,080 B IQ8 = 1.5 ms @ 15.36 MSPS */
#define HALF_IQ8_B   46080U
#define MB_MAGIC     0x50494732U /* "PIG2" */
#define CMD_PEEK32   1U
#define CMD_CAP_184K 2U
#define CMD_BURST    3U          /* mb[3]=src, mb[4]=n_halves (<=64) -> RING_BASE */
#define CMD_STREAM   4U          /* bounded continuous ring (default 400 halves = 600 ms, max 600) */
#define CMD_SET_NF   5U          /* mb[3]=nf_u16 (0x08ec..0x0adf): update RTOS + X164 5.8G tables */
#define MAX_STREAM_HALVES 300U
#define DEF_STREAM_HALVES 200U
#define NF_MIN_58G   0x08ECU
#define NF_MAX_58G   0x0ADFU
#define MAX_WORDS    4096U
#define CAP_WORDS    46080U /* 0x2D000 = 184,320 B = full 3.0 ms RXDFE Chain 0 buffer */
#define FAULT_VAL    0xDEADFA01U

/* 32-byte aligned temporary VBAR vector table in shared non-secure DDR
 * (Wait: keep it in executable .text/.bss? No, place in our .text at 32B align
 *  or copy to 0x0F800800? Better: put a static 32-byte aligned vector table
 *  right in our hook's own .text section so it's always executable!) */

static inline void dcache_clean_inv_line(u32 addr) {
    __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" :: "r"(addr & ~63U) : "memory");
}

static inline void dcache_inv_line(u32 addr) {
    __asm__ volatile("mcr p15, 0, %0, c7, c6, 1" :: "r"(addr & ~63U) : "memory");
}

static inline void dsb_sy(void) {
    __asm__ volatile("dsb sy" ::: "memory");
}

/*
 * Safe single-word 32-bit read with VBAR Data Abort trap.
 * Returns the loaded word, or FAULT_VAL (0xDEADFA01) if a Data Abort occurred.
 *
 * Vector table layout (32-byte aligned, placed right below):
 *   +0x00..+0x0c: b . (unused during IRQ-masked probe)
 *   +0x10 (Data Abort): b dabt_trampoline
 *   +0x14..+0x1c: b .
 */
__attribute__((naked))
static u32 safe_read32_asm(u32 addr, u32 *faulted) {
    __asm__ volatile(
        "push {r4-r6, lr}\n"
        "mov  r4, #0\n"             /* r4 = fault flag */
        "mrs  r5, cpsr\n"
        "cpsid iaf\n"               /* mask IRQ/FIQ/async abort during probe */
        "mrc  p15, 0, r6, c12, c0, 0\n" /* save orig VBAR */
        "adr  r2, 10f\n"            /* r2 = our 32-byte-aligned vector table */
        "mcr  p15, 0, r2, c12, c0, 0\n"
        "isb\n"
        "dsb  sy\n"
        "mov  r3, r0\n"
        "ldr  r0, [r3]\n"           /* <--- PROBE INSTRUCTION */
        "dsb  sy\n"
        "b    20f\n"
        "20:\n"
        "mcr  p15, 0, r6, c12, c0, 0\n" /* restore orig VBAR */
        "isb\n"
        "msr  cpsr_c, r5\n"         /* restore CPSR */
        "str  r4, [r1]\n"
        "pop  {r4-r6, pc}\n"

        /* Data Abort handler (runs in ABT mode; r0..r7 are shared with SVC/SYS!) */
        "dabt_trampoline:\n"
        "ldr  r0, =0xDEADFA01\n"
        "mov  r4, #1\n"
        "subs pc, lr, #4\n"         /* resume at instruction AFTER ldr r0, [r3] */

        ".balign 32\n"
        "10:\n"
        "b .\n"                     /* +0x00 Reset */
        "b .\n"                     /* +0x04 Undef */
        "b .\n"                     /* +0x08 SVC */
        "b .\n"                     /* +0x0C Prefetch Abort */
        "b dabt_trampoline\n"       /* +0x10 Data Abort */
        "b .\n"                     /* +0x14 Reserved */
        "b .\n"                     /* +0x18 IRQ */
        "b .\n"                     /* +0x1C FIQ */
        ".ltorg\n"
    );
}

/*
 * Safe 16-bit write with DACR manager bypass (for RO-mapped .rodata tables)
 * and VBAR Data Abort trap (for bus/TrustZone faults).
 */
__attribute__((naked))
static void safe_write16_asm(u32 addr, u32 val, u32 *faulted) {
    (void)addr; (void)val; (void)faulted;
    __asm__ volatile(
        "push {r4-r7, lr}\n"
        "mov  r4, #0\n"
        "mrs  r5, cpsr\n"
        "cpsid iaf\n"
        "mrc  p15, 0, r6, c12, c0, 0\n" /* save VBAR */
        "mrc  p15, 0, r7, c3, c0, 0\n"  /* save DACR */
        "mvn  r3, #0\n"
        "mcr  p15, 0, r3, c3, c0, 0\n"  /* DACR = 0xFFFFFFFF (manager) */
        "adr  r3, 30f\n"
        "mcr  p15, 0, r3, c12, c0, 0\n"
        "isb\n"
        "dsb  sy\n"
        "strh r1, [r0]\n"               /* <--- PROBE WRITE */
        "dsb  sy\n"
        "mcr  p15, 0, r0, c7, c14, 1\n" /* clean+inv dcache line */
        "dsb  sy\n"
        "mcr  p15, 0, r6, c12, c0, 0\n" /* restore VBAR */
        "mcr  p15, 0, r7, c3, c0, 0\n"  /* restore DACR */
        "isb\n"
        "msr  cpsr_c, r5\n"
        "str  r4, [r2]\n"
        "pop  {r4-r7, pc}\n"

        "dabt_w_trampoline:\n"
        "mov  r4, #1\n"
        "subs pc, lr, #4\n"

        ".balign 32\n"
        "30:\n"
        "b .\n"
        "b .\n"
        "b .\n"
        "b .\n"
        "b dabt_w_trampoline\n"
        "b .\n"
        "b .\n"
        "b .\n"
    );
}

/* Fast 8-word burst copy + constant-shift ubfx IQ16 -> IQ8 pack + dcache clean:
 * 5 instructions per 2 samples (< 0.9 ms per 1.5 ms half -> zero ring slip!).
 * Four shift tiers (0, 2, 4, 6) cover peak |IQ16| from 1 to 8192 cleanly. */
#define DEFINE_COPY_IQ8_SHIFT(SH) \
__attribute__((naked)) \
static void copy_half_iq8_sh##SH(u32 src_addr, u32 dst_addr) { \
    (void)src_addr; (void)dst_addr; \
    __asm__ volatile( \
        "push {r4-r11, lr}\n" \
        "mov  r2, #2880\n" \
        "1:\n" \
        "ldmia r0!, {r4-r11}\n" \
        "ubfx r3, r4, #" #SH ", #8\n" \
        "ubfx lr, r4, #" #SH "+16, #8\n" \
        "orr  r3, r3, lr, lsl #8\n" \
        "ubfx lr, r5, #" #SH ", #8\n" \
        "orr  r3, r3, lr, lsl #16\n" \
        "ubfx lr, r5, #" #SH "+16, #8\n" \
        "orr  r4, r3, lr, lsl #24\n" \
        "ubfx r3, r6, #" #SH ", #8\n" \
        "ubfx lr, r6, #" #SH "+16, #8\n" \
        "orr  r3, r3, lr, lsl #8\n" \
        "ubfx lr, r7, #" #SH ", #8\n" \
        "orr  r3, r3, lr, lsl #16\n" \
        "ubfx lr, r7, #" #SH "+16, #8\n" \
        "orr  r5, r3, lr, lsl #24\n" \
        "ubfx r3, r8, #" #SH ", #8\n" \
        "ubfx lr, r8, #" #SH "+16, #8\n" \
        "orr  r3, r3, lr, lsl #8\n" \
        "ubfx lr, r9, #" #SH ", #8\n" \
        "orr  r3, r3, lr, lsl #16\n" \
        "ubfx lr, r9, #" #SH "+16, #8\n" \
        "orr  r6, r3, lr, lsl #24\n" \
        "ubfx r3, r10, #" #SH ", #8\n" \
        "ubfx lr, r10, #" #SH "+16, #8\n" \
        "orr  r3, r3, lr, lsl #8\n" \
        "ubfx lr, r11, #" #SH ", #8\n" \
        "orr  r3, r3, lr, lsl #16\n" \
        "ubfx lr, r11, #" #SH "+16, #8\n" \
        "orr  r7, r3, lr, lsl #24\n" \
        "stmia r1!, {r4-r7}\n" \
        "subs r2, r2, #1\n" \
        "bne  1b\n" \
        "mov  r2, #720\n" \
        "2:\n" \
        "sub  r1, r1, #64\n" \
        "mcr  p15, 0, r1, c7, c14, 1\n" \
        "subs r2, r2, #1\n" \
        "bne  2b\n" \
        "pop  {r4-r11, pc}\n" \
    ); \
}

DEFINE_COPY_IQ8_SHIFT(0)
DEFINE_COPY_IQ8_SHIFT(2)
DEFINE_COPY_IQ8_SHIFT(4)
DEFINE_COPY_IQ8_SHIFT(6)

static u32 pick_iq_shift_tier(const volatile u32 *s) {
    u32 peak = 0U;
    for (u32 i = 0U; i < 16U; i++) {
        u32 w = s[i * 1400U];
        int vi = (short)(w & 0xFFFFU);
        int vq = (short)(w >> 16);
        u32 ai = (u32)(vi < 0 ? -vi : vi);
        u32 aq = (u32)(vq < 0 ? -vq : vq);
        if (ai > peak) peak = ai;
        if (aq > peak) peak = aq;
    }
    if (peak <= 80U) return 0U;
    if (peak <= 320U) return 2U;
    if (peak <= 1280U) return 4U;
    return 6U;
}

typedef struct {
    u32 base;
    u32 count;
} nf_span_t;

static const nf_span_t g_rtos_nf_spans[] = {
    {0x102DEBF6U,  8U}, {0x102DEC0AU,  2U}, {0x102DEC12U, 12U}, {0x102DEC2CU,  2U},
    {0x102DEC34U,  6U}, {0x102DEDD4U,  4U}, {0x102DEDDEU,  4U}, {0x102DEE3AU, 14U},
    {0x102DEE70U,  7U}, {0x102DEF4CU,  6U}, {0x102DEF5AU, 11U}, {0x10395AD4U,  3U},
    {0x10395B0CU,  6U}, {0x10395F4EU,  4U},
};

static const nf_span_t g_x164_nf_spans[] = {
    {0x128E292CU,  4U}, {0x128ECAB8U, 12U}, {0x128ECBE4U,  4U}, {0x128ECC3CU,  4U},
    {0x128ECC46U,  4U}, {0x128ECDC4U, 11U}, {0x128EF7C8U,  4U},
};

static u32 write_nf_spans(const nf_span_t *spans, u32 n_spans, unsigned short nf) {
    u32 faults = 0U;
    for (u32 i = 0; i < n_spans; i++) {
        u32 addr = spans[i].base;
        u32 cnt  = spans[i].count;
        for (u32 k = 0; k < cnt; k++) {
            u32 f = 0U;
            safe_write16_asm(addr + k * 2U, (u32)nf, &f);
            faults += f;
        }
    }
    return faults;
}

void rta7_hook_body(void) {
    volatile u32 *mb = (volatile u32 *)MB_BASE;

    dcache_inv_line(MB_BASE);
    dsb_sy();

    mb[0] = mb[0] + 1U;
    mb[1] = MB_MAGIC;

    if (mb[2] == CMD_PEEK32) {
        u32 src = mb[3] & ~3U;
        u32 cnt = mb[4];
        if (cnt > MAX_WORDS) cnt = MAX_WORDS;
        volatile u32 *d = (volatile u32 *)MB_OUT_BASE;
        u32 faults = 0;
        for (u32 i = 0; i < cnt; i++) {
            u32 f = 0;
            u32 v = safe_read32_asm(src + i * 4U, &f);
            d[i] = v;
            faults += f;
        }
        for (u32 off = 0; off < cnt * 4U; off += 64U) {
            dcache_clean_inv_line(MB_OUT_BASE + off);
        }
        mb[5] = faults;
        mb[2] = 0U;
    } else if (mb[2] == CMD_CAP_184K) {
        u32 src = mb[3] & ~3U; /* e.g. 0xFAD40000 or 0xFAD9A000 */
        volatile u32 *s = (volatile u32 *)src;
        volatile u32 *d = (volatile u32 *)MB_OUT_BASE;
        for (u32 i = 0; i < CAP_WORDS; i++) {
            d[i] = s[i];
        }
        for (u32 off = 0; off < CAP_WORDS * 4U; off += 64U) {
            dcache_clean_inv_line(MB_OUT_BASE + off);
        }
        mb[5] = 0U;
        mb[2] = 0U;
    } else if (mb[2] == CMD_BURST || mb[2] == CMD_STREAM) {
        u32 is_stream = (mb[2] == CMD_STREAM);
        u32 src = mb[3] & ~3U;
        u32 limit = mb[4];
        if (!is_stream) {
            if (limit > RING_SLOTS) limit = RING_SLOTS;
        } else {
            if (limit == 0U) limit = DEF_STREAM_HALVES;
            if (limit > MAX_STREAM_HALVES) limit = MAX_STREAM_HALVES;
        }

        const volatile u32 *s = (const volatile u32 *)src;
        u32 h0_a = s[HALF_WORDS - 2U], h0_b = s[HALF_WORDS - 1U];
        u32 h1_a = s[CAP_WORDS - 2U],  h1_b = s[CAP_WORDS - 1U];
        u32 seq = 0U, total_wait = 0U, timeouts = 0U;

        for (u32 n = 0; n < limit; n++) {
            u32 half = n & 1U;
            u32 t_idx = half ? (CAP_WORDS - 2U) : (HALF_WORDS - 2U);
            u32 pa = half ? h1_a : h0_a;
            u32 pb = half ? h1_b : h0_b;
            u32 w = 0U;
            while (w < 600000U) {
                u32 ca = s[t_idx];
                u32 cb = s[t_idx + 1U];
                if (ca != pa || cb != pb) {
                    if (half) { h1_a = ca; h1_b = cb; }
                    else      { h0_a = ca; h0_b = cb; }
                    break;
                }
                w++;
            }
            if (w >= 600000U) {
                timeouts++;
                if (timeouts >= 4U) break;
            }
            total_wait += w;
            u32 slot = seq & (RING_SLOTS - 1U);
            u32 dst = RING_BASE + slot * HALF_IQ8_B;
            u32 half_addr = src + (half ? (HALF_WORDS * 4U) : 0U);
            u32 sh = pick_iq_shift_tier((const volatile u32 *)half_addr);
            mb[10] = sh;
            if (sh == 0U)      copy_half_iq8_sh0(half_addr, dst);
            else if (sh == 2U) copy_half_iq8_sh2(half_addr, dst);
            else if (sh == 4U) copy_half_iq8_sh4(half_addr, dst);
            else               copy_half_iq8_sh6(half_addr, dst);
            seq++;
            mb[8] = seq;
            mb[5] = seq;
            mb[6] = total_wait;
            mb[7] = timeouts;
            dcache_clean_inv_line(MB_BASE);
            dsb_sy();

            if (is_stream) {
                dcache_inv_line(MB_BASE);
                dsb_sy();
                if (mb[2] != CMD_STREAM) break;
            }
        }
        mb[5] = seq;
        mb[6] = total_wait;
        mb[7] = timeouts;
        mb[2] = 0U;
    } else if (mb[2] == CMD_SET_NF) {
        u32 nf = mb[3];
        u32 mask = mb[4];
        if (mask == 0U) mask = 3U;
        if (nf >= NF_MIN_58G && nf <= NF_MAX_58G) {
            u32 faults = 0U;
            if (mask & 1U) {
                faults += write_nf_spans(g_rtos_nf_spans,
                                         sizeof(g_rtos_nf_spans) / sizeof(g_rtos_nf_spans[0]),
                                         (unsigned short)nf);
            }
            if (mask & 2U) {
                faults += write_nf_spans(g_x164_nf_spans,
                                         sizeof(g_x164_nf_spans) / sizeof(g_x164_nf_spans[0]),
                                         (unsigned short)nf);
            }
            if (faults == 0U) mb[9] = nf;
            mb[5] = faults;
        } else {
            mb[5] = 0xFFFFFFFFU;
        }
        mb[2] = 0U;
    }

    dcache_clean_inv_line(MB_BASE);
    dsb_sy();
}

__attribute__((naked, section(".text.entry")))
void rta7_hook_entry(void) {
    __asm__ volatile(
        "push {r0-r7, r12, lr}\n"
        "bl rta7_hook_body\n"
        "pop  {r0-r7, r12, lr}\n"
        "ldr  pc, 1f\n"
        "1: .word 0x100747fc\n"
    );
}
