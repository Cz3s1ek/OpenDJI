/*
 * test_m7_cache.c — host model test for the AP hook's D-cache window (m7_cache.h).
 *
 * This is a *model*, not a hardware test.  It simulates a 4-way 8 KiB D-cache with
 * 32-byte lines, a 16-entry MPU with region priority, and a backing store that a DMA
 * master writes behind the core's back.  It proves that the sequence in m7_cache.h
 * has the intended effects on that model:
 *
 *   T1  invalidate-before-enable drops a stale line
 *   T2  clean-then-disable writes a dirty frame buffer back
 *   T3  an access outside the window is never cached
 *   T4  the target/window gate refuses the shipped ring and accepts the quiet window
 *   T5  a cacheable stock region overlapping the window refuses (M7C_ERR_OVERLAP), and
 *       a cacheable region elsewhere still refuses (M7C_ERR_STOCK_CACHEABLE)
 *   T6  a DMA write is invisible until an invalidate (why the per-frame invalidate exists)
 *   T7  the cacheable window outranks the non-cacheable SHARERAM region (R13 > R12)
 *   T8  m7c_off leaves CCR.DC clear, RASR[13] = 0 and RNR back at 12
 *   T9  the mapped window is exactly [0x73340000, 0x733c0000): first and last byte
 *       cacheable, the bytes either side not
 *   T10 the ring + frame buffer arithmetic that the hook's compile-time checks enforce
 *
 * It cannot prove anything about the real core: no timing, no AXI behaviour, no
 * interaction with the radio's own tasks, and no guarantee that the modelled MPU
 * priority or maintenance semantics match a given Cortex-M7 implementation exactly.
 * Those need the bench plan in findings/sdr/m7-dcache.md.
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "m7_cache.h"

#define MEM_BASE   0x73000000u
#define MEM_SPAN   0x00400000u          /* 4 MiB SHARERAM aperture */

#define NSETS  64u
#define NWAYS  4u
#define LINESZ 32u
#define NLINES (NSETS * NWAYS)

struct line {
    uint32_t tag;      /* addr >> 5, valid only when valid != 0 */
    uint8_t  valid;
    uint8_t  dirty;
    uint8_t  data[LINESZ];
};

struct region {
    uint32_t base;
    uint32_t size;
    uint32_t rasr;
};

struct model {
    uint8_t  mem[MEM_SPAN];
    struct line cache[NLINES];
    uint32_t rr[NSETS];                /* round-robin replacement per set */
    struct region mpu[16];
    uint32_t rnr, rbar, ccr, csselr;
    uint32_t ccsidr;
    int      irq_depth;
    /* counters */
    uint32_t fills, uncached, writebacks, evictions;
};

static struct model m;

static int failures;
#define CHECK(cond, ...) do { \
    if (!(cond)) { printf("  FAIL: "); printf(__VA_ARGS__); printf("\n"); failures++; } \
} while (0)

/* ---- backing store -------------------------------------------------------- */

static uint8_t *phys(uint32_t addr)
{
    if (addr < MEM_BASE || addr >= MEM_BASE + MEM_SPAN) return NULL;
    return &m.mem[addr - MEM_BASE];
}

/* ---- MPU ------------------------------------------------------------------ */

static int region_covers(const struct region *rg, uint32_t addr)
{
    uint32_t sub, i;
    if ((rg->rasr & M7C_RASR_EN) == 0u) return 0;
    if (addr < rg->base || addr >= rg->base + rg->size) return 0;
    sub = rg->size / 8u;
    if (sub == 0u) return 0;
    i = (addr - rg->base) / sub;
    return (((rg->rasr >> 8) & 0xffu) & (1u << i)) ? 0 : 1;   /* SRD */
}

static int region_for(uint32_t addr)
{
    int best = -1;
    for (int r = 0; r < 16; r++) {
        if (region_covers(&m.mpu[r], addr)) best = r;
    }
    return best;                       /* highest region number wins */
}

static int addr_cacheable(uint32_t addr)
{
    int r = region_for(addr);
    if (r < 0) return 0;
    /* XN only stops instruction fetches; it says nothing about data caching. */
    return m7c_rasr_cacheable(m.mpu[r].rasr);
}

/* ---- cache --------------------------------------------------------------- */

static struct line *line_for(uint32_t line_addr, int alloc)
{
    uint32_t set = (line_addr >> 5) % NSETS;
    struct line *victim = NULL;
    for (uint32_t w = 0; w < NWAYS; w++) {
        struct line *l = &m.cache[set * NWAYS + w];
        if (l->valid && l->tag == (line_addr >> 5)) return l;
        if (!l->valid) { victim = l; break; }
    }
    if (!victim) {
        if (!alloc) return NULL;
        victim = &m.cache[set * NWAYS + m.rr[set]];
        m.rr[set] = (m.rr[set] + 1u) % NWAYS;
        if (victim->dirty) {
            uint8_t *p = phys(victim->tag << 5);
            if (p) memcpy(p, victim->data, LINESZ);
            m.writebacks++;
        }
        m.evictions++;
    }
    if (!alloc) return NULL;
    victim->tag = line_addr >> 5;
    victim->valid = 0;                 /* the caller fills it (read-allocate) */
    victim->dirty = 0;
    return victim;
}

static uint32_t cpu_read32(uint32_t addr)
{
    uint32_t line_addr = addr & ~(LINESZ - 1u);
    uint32_t off = addr & (LINESZ - 1u);
    uint32_t v;
    if (!addr_cacheable(addr) || (m.ccr & M7C_CCR_DC) == 0u) {
        uint8_t *p = phys(addr);
        m.uncached++;
        if (!p) return 0xdeadbeefu;
        memcpy(&v, p, 4);
        return v;
    }
    struct line *l = line_for(line_addr, 1);
    if (!l->valid) {
        uint8_t *p = phys(line_addr);
        if (!p) return 0xdeadbeefu;
        memcpy(l->data, p, LINESZ);
        l->valid = 1;
        l->dirty = 0;
        m.fills++;
    }
    memcpy(&v, l->data + off, 4);
    return v;
}

static void cpu_write32(uint32_t addr, uint32_t v)
{
    uint32_t line_addr = addr & ~(LINESZ - 1u);
    uint32_t off = addr & (LINESZ - 1u);
    if (!addr_cacheable(addr) || (m.ccr & M7C_CCR_DC) == 0u) {
        uint8_t *p = phys(addr);
        m.uncached++;
        if (p) memcpy(p, &v, 4);
        return;
    }
    struct line *l = line_for(line_addr, 1);
    if (!l->valid) {
        uint8_t *p = phys(line_addr);
        if (p) memcpy(l->data, p, LINESZ);   /* write-allocate reads the line first */
        l->valid = 1;
        l->dirty = 0;
        m.fills++;
    }
    memcpy(l->data + off, &v, 4);
    l->dirty = 1;
}

/* The DMA master: writes memory, bypasses the cache entirely. */
static void dma_write32(uint32_t addr, uint32_t v)
{
    uint8_t *p = phys(addr);
    if (p) memcpy(p, &v, 4);
}

/* ---- maintenance --------------------------------------------------------- */

static void maint_all(uint32_t reg)
{
    uint32_t sets = (m.ccsidr >> 13) & 0x7fffu, ways = (m.ccsidr >> 3) & 0x3ffu;
    for (uint32_t s = 0; s < sets; s++) {
        for (uint32_t w = 0; w < ways; w++) {
            struct line *l = &m.cache[s * NWAYS + w];
            if (!l->valid) continue;
            if (reg == M7C_SCB_DCCISW && l->dirty) {
                uint8_t *p = phys(l->tag << 5);
                if (p) memcpy(p, l->data, LINESZ);
                m.writebacks++;
            }
            l->valid = 0;
            l->dirty = 0;
        }
    }
}

static void maint_span(uint32_t reg, uint32_t addr)
{
    uint32_t line_addr = addr & ~(LINESZ - 1u);
    struct line *l = line_for(line_addr, 0);
    if (!l || !l->valid) return;
    if (reg == M7C_SCB_DCCMVAC && l->dirty) {
        uint8_t *p = phys(l->tag << 5);
        if (p) memcpy(p, l->data, LINESZ);
        m.writebacks++;
        l->dirty = 0;
    } else if (reg == M7C_SCB_DCIMVAC) {
        l->valid = 0;
        l->dirty = 0;
    }
}

/* ---- the hw vtable the header calls -------------------------------------- */

static void hw_wr(uint32_t addr, uint32_t val)
{
    switch (addr) {
    case M7C_MPU_RNR:  m.rnr = val; break;
    case M7C_MPU_RBAR: {
        uint32_t r = val & 0xfu;
        m.rbar = val;
        if (val & 0x10u) m.rnr = r;          /* VALID selects the region for RASR */
        break;
    }
    case M7C_MPU_RASR: {
        uint32_t r = m.rnr & 0xfu;
        m.mpu[r].rasr = val;
        m.mpu[r].base = m.rbar & ~0x1fu;
        m.mpu[r].size = (val & M7C_RASR_EN) ? m7c_rasr_size(val) : 0u;
        break;
    }
    case M7C_SCB_CCR:    m.ccr = val; break;
    case M7C_SCB_CSSELR: m.csselr = val; break;
    case M7C_SCB_DCISW:
    case M7C_SCB_DCCISW: maint_all(addr); break;
    case M7C_SCB_DCIMVAC:
    case M7C_SCB_DCCMVAC: maint_span(addr, val); break;
    default: {
        /* any other write is a memory access by the core */
        cpu_write32(addr, val);
        break;
    }
    }
}

static uint32_t hw_rd(uint32_t addr)
{
    switch (addr) {
    case M7C_MPU_RNR:  return m.rnr;
    case M7C_MPU_RBAR: return m.mpu[m.rnr & 0xfu].base;
    case M7C_MPU_RASR: return m.mpu[m.rnr & 0xfu].rasr;
    case M7C_SCB_CCR:  return m.ccr;
    case M7C_SCB_CCSIDR: return m.ccsidr;
    case M7C_SCB_CSSELR: return m.csselr;
    default: return cpu_read32(addr);
    }
}

static void hw_barrier(void) { /* dsb/isb: the model is sequentially consistent */ }
static void hw_irq_off(void) { m.irq_depth++; }
static void hw_irq_on(void)  { if (m.irq_depth) m.irq_depth--; }

static const struct m7_cache_hw hw = { hw_wr, hw_rd, hw_barrier, hw_irq_off, hw_irq_on };

/* ---- fixture ------------------------------------------------------------- */

#define QUIET_BASE M7C_QUIET_BASE
#define QUIET_LEN  M7C_QUIET_LEN
#define RING_BASE  0x731d8000u
#define RING_LEN   0x001e0000u
#define SUBFRAME   M7C_SUBFRAME
#define RING_BYTES (4u * SUBFRAME)              /* 4 subframes = 0x78000 */
#define FB_ADDR    (QUIET_BASE + RING_BYTES)    /* 0x733b8000, frame buffer */
#define FB_LEN     (QUIET_LEN - RING_BYTES)     /* 0x8000 = 32 KiB */
#define OUT_ADDR   0x73100000u                  /* uncached .bss stand-in */

static void reset(void)
{
    memset(&m, 0, sizeof m);
    /* CCSIDR: 8 KiB, 4-way, 32-byte lines -> 64 sets. */
    m.ccsidr = (63u << 13) | (3u << 3) | 2u;
    m.ccr = 0x00040200u;                       /* stock: D-cache off */
    /* Stock R12: 0x73000000..0x733fffff, Normal non-cacheable, XN, RW (0x1308002b). */
    m.mpu[12].base = 0x73000000u;
    m.mpu[12].size = 0x00400000u;
    m.mpu[12].rasr = 0x1308002bu;
    /* Stock R4: .bss at 0x61000000, 2 MiB, Normal non-cacheable. */
    m.mpu[4].base = 0x61000000u;
    m.mpu[4].size = 0x00200000u;
    m.mpu[4].rasr = 0x1308002au;
}

/* Plant a valid, stale line without going through the MPU, i.e. what an earlier
 * command could have left in a cache whose contents are architecturally undefined. */
static void plant_stale(uint32_t addr, uint32_t v)
{
    struct line *l = line_for(addr & ~(LINESZ - 1u), 1);
    memset(l->data, 0, LINESZ);
    memcpy(l->data + (addr & (LINESZ - 1u)), &v, 4);
    l->valid = 1;
    l->dirty = 0;
}

/* ---- tests --------------------------------------------------------------- */

static void t1_invalidate_before_enable(void)
{
    printf("T1 invalidate-before-enable drops a stale line\n");
    reset();
    plant_stale(RING_BASE, 0x11111111u);
    dma_write32(RING_BASE, 0x22222222u);
    int rc = m7c_on(&hw, M7C_TARGET_N3_0900, QUIET_BASE, QUIET_LEN);
    CHECK(rc == M7C_OK, "m7c_on rc=%d", rc);
    struct line *l = line_for(RING_BASE & ~(LINESZ - 1u), 0);
    CHECK(!l || !l->valid, "stale line survived m7c_on");
    /* and a read of the same address now sees what the DMA wrote, not the stale line */
    dma_write32(QUIET_BASE, 0x33333333u);
    CHECK(cpu_read32(QUIET_BASE) == 0x33333333u, "read after enable saw stale data");
    m7c_off(&hw);
}

static void t2_clean_then_disable_flushes(void)
{
    printf("T2 clean-then-disable writes a dirty line back\n");
    reset();
    uint32_t old = 0xaaaaaaaa, nw = 0x55555555;
    memcpy(phys(FB_ADDR), &old, 4);
    int rc = m7c_on(&hw, M7C_TARGET_N3_0900, QUIET_BASE, QUIET_LEN);
    CHECK(rc == M7C_OK, "m7c_on rc=%d", rc);
    cpu_write32(FB_ADDR, nw);
    uint32_t in_mem; memcpy(&in_mem, phys(FB_ADDR), 4);
    CHECK(in_mem == old, "write went through the cache (dirty line expected), got 0x%08x", in_mem);
    m7c_off(&hw);
    memcpy(&in_mem, phys(FB_ADDR), 4);
    CHECK(in_mem == nw, "m7c_off did not write the dirty line back, mem=0x%08x", in_mem);
    CHECK((m.ccr & M7C_CCR_DC) == 0u, "CCR.DC still set after off");
}

static void t3_outside_never_cached(void)
{
    printf("T3 access outside the window is never cached\n");
    reset();
    uint32_t v0 = 0x0badf00d;
    memcpy(phys(OUT_ADDR), &v0, 4);
    int rc = m7c_on(&hw, M7C_TARGET_N3_0900, QUIET_BASE, QUIET_LEN);
    CHECK(rc == M7C_OK, "m7c_on rc=%d", rc);
    m.uncached = 0; m.fills = 0;
    CHECK(cpu_read32(OUT_ADDR) == v0, "read outside window");
    CHECK(cpu_read32(OUT_ADDR) == v0, "read outside window again");
    CHECK(m.uncached == 2u, "expected 2 uncached reads, got %u", m.uncached);
    CHECK(m.fills == 0u, "expected no line fill, got %u", m.fills);
    CHECK(!line_for(OUT_ADDR & ~(LINESZ - 1u), 0), "a line was allocated outside the window");
    m7c_off(&hw);
}

static void t4_target_gate(void)
{
    uint32_t rb, rl, srd;
    printf("T4 target/window gate\n");
    CHECK(m7c_range_ok(M7C_TARGET_N3_0900, QUIET_BASE, QUIET_LEN) == M7C_OK,
          "quiet window rejected");
    CHECK(m7c_range_ok(M7C_TARGET_N3_0900, RING_BASE, RING_LEN) == M7C_ERR_RANGE,
          "the shipped 1.5 MiB ring at 0x731d8000 must be refused (overlaps stock I/Q blocks)");
    CHECK(m7c_range_ok(M7C_TARGET_N3_0900, QUIET_BASE, 0x000c0000u) == M7C_ERR_RANGE,
          "window past 0x733bffff must be refused");
    CHECK(m7c_range_ok(M7C_TARGET_N3_0900, QUIET_BASE + 0x1000u, 0x00040000u) == M7C_ERR_ALIGN,
          "misaligned window must be refused");
    CHECK(m7c_range_ok(M7C_TARGET_N3_0900, 0x73200000u, 0x00040000u) == M7C_ERR_RANGE,
          "stock I/Q block A must be refused");
    CHECK(m7c_range_ok(M7C_TARGET_N3_0900, 0x733c0000u, 0x00040000u) == M7C_ERR_RANGE,
          "CP window at 0x733c0000 must be refused");
    CHECK(m7c_range_ok(M7C_TARGET_N3_0900, QUIET_BASE - 0x40000u, QUIET_LEN) == M7C_ERR_RANGE,
          "a window starting one 256 KiB below the quiet base must be refused");
    CHECK(m7c_range_ok(M7C_TARGET_G3_1400, QUIET_BASE, QUIET_LEN) == M7C_ERR_RANGE,
          "G3 1400 must be refused (no plaintext image, no evidence)");
    CHECK(m7c_range_ok(M7C_TARGET_G3_1600, QUIET_BASE, QUIET_LEN) == M7C_OK,
          "G3 1600 measured window rejected");
    CHECK(m7c_range_ok(M7C_TARGET_G3_1600, RING_BASE, RING_LEN) == M7C_ERR_RANGE,
          "G3 stock ring must stay outside the optional cache window");

    /* the exact plan for the only window we allow: 1 MiB region, sub-regions 0,1,6,7 off */
    CHECK(m7c_plan(QUIET_BASE, QUIET_LEN, &rb, &rl, &srd) == M7C_OK, "plan failed");
    CHECK(rb == 0x73300000u && rl == 0x00100000u && srd == 0xc3u,
          "plan = base 0x%08x len 0x%x srd 0x%02x", rb, rl, srd);
    CHECK(m7c_rasr(rl, srd) == 0x130bc327u, "RASR = 0x%08x", m7c_rasr(rl, srd));
    CHECK(m7c_rasr_cacheable(m7c_rasr(rl, srd)), "our own RASR must decode as cacheable");
    CHECK(!m7c_rasr_cacheable(0x1308002bu), "R12 (non-cacheable) must not decode as cacheable");
    /* no enabled sub-region may reach outside the quiet window */
    {
        uint32_t sub = rl / 8u, i;
        for (i = 0u; i < 8u; i++) {
            if (srd & (1u << i)) continue;
            uint32_t s = rb + i * sub;
            CHECK(s >= QUIET_BASE && s + sub <= QUIET_BASE + QUIET_LEN,
                  "enabled sub-region %u at 0x%08x escapes the quiet window", i, s);
        }
    }
}

static void t5_stock_cacheable_interlock(void)
{
    printf("T5 cacheable stock regions: overlap refuses specifically, elsewhere refuses too\n");
    /* A cacheable region that covers the window: that is the memory stock's own DMA
     * writes, so it must be named and refused before anything is mapped. */
    reset();
    m.mpu[5].base = 0x73200000u;               /* covers 0x73200000..0x733fffff */
    m.mpu[5].size = 0x00200000u;
    m.mpu[5].rasr = m7c_rasr(0x00200000u, 0u);  /* stock left it write-back cacheable */
    CHECK(m7c_overlap_cacheable(&hw, QUIET_BASE, QUIET_LEN) == 6,
          "expected region 5 (5+1), got %d", m7c_overlap_cacheable(&hw, QUIET_BASE, QUIET_LEN));
    int rc = m7c_on(&hw, M7C_TARGET_N3_0900, QUIET_BASE, QUIET_LEN);
    CHECK(rc == M7C_ERR_OVERLAP, "expected M7C_ERR_OVERLAP, got %d", rc);
    CHECK((m.ccr & M7C_CCR_DC) == 0u, "CCR.DC set despite refusal");
    CHECK((m.mpu[13].rasr & M7C_RASR_EN) == 0u, "region 13 mapped despite refusal");

    /* The window's last byte is 0x733bffff, so a cacheable region that ends exactly at
     * 0x73340000 does not overlap and must not be reported by the overlap interlock. */
    reset();
    m.mpu[7].base = 0x73300000u;
    m.mpu[7].size = 0x00040000u;               /* 0x73300000..0x7333ffff */
    m.mpu[7].rasr = m7c_rasr(0x00040000u, 0u);
    CHECK(m7c_overlap_cacheable(&hw, QUIET_BASE, QUIET_LEN) == 0,
          "a region ending at the window base must not overlap");
    /* ... but CCR.DC is core-wide, so m7c_on must still refuse it. */
    CHECK(m7c_stock_cacheable(&hw) == 8, "expected region 7 (7+1), got %d",
          m7c_stock_cacheable(&hw));
    rc = m7c_on(&hw, M7C_TARGET_N3_0900, QUIET_BASE, QUIET_LEN);
    CHECK(rc == M7C_ERR_STOCK_CACHEABLE, "non-overlapping cacheable region must refuse, got %d", rc);

    /* A cacheable region that does not overlap the window is just as dangerous: with
     * CCR.DC on, stock would allocate lines for memory it gives to a DMA and never
     * clean them.  It must refuse too. */
    reset();
    m.mpu[1].base = 0x61000000u;               /* the hook's own .bss, elsewhere */
    m.mpu[1].size = 0x00200000u;
    m.mpu[1].rasr = m7c_rasr(0x00200000u, 0u);
    rc = m7c_on(&hw, M7C_TARGET_N3_0900, QUIET_BASE, QUIET_LEN);
    CHECK(rc == M7C_ERR_STOCK_CACHEABLE, "non-overlapping cacheable region must refuse, got %d", rc);
}

static void t6_dma_invisible_until_invalidate(void)
{
    printf("T6 a DMA write is invisible until an invalidate\n");
    reset();
    int rc = m7c_on(&hw, M7C_TARGET_N3_0900, QUIET_BASE, QUIET_LEN);
    CHECK(rc == M7C_OK, "m7c_on rc=%d", rc);
    dma_write32(QUIET_BASE, 0x0000beefu);
    CHECK(cpu_read32(QUIET_BASE) == 0x0000beefu, "first read should miss and fill");
    dma_write32(QUIET_BASE, 0x0000cafeu);
    CHECK(cpu_read32(QUIET_BASE) == 0x0000beefu, "expected the stale line (that is the bug)");
    m7c_invalidate_all(&hw);
    CHECK(cpu_read32(QUIET_BASE) == 0x0000cafeu, "invalidate did not drop the stale line");
    m7c_off(&hw);
}

static void t7_region_priority(void)
{
    printf("T7 R13 outranks the non-cacheable R12\n");
    reset();
    int rc = m7c_on(&hw, M7C_TARGET_N3_0900, QUIET_BASE, QUIET_LEN);
    CHECK(rc == M7C_OK, "m7c_on rc=%d", rc);
    CHECK(region_for(QUIET_BASE) == 13, "region_for picked %d", region_for(QUIET_BASE));
    CHECK(addr_cacheable(QUIET_BASE), "window not cacheable");
    CHECK(!addr_cacheable(RING_BASE), "rest of SHARERAM became cacheable");
    m7c_off(&hw);
}

static void t8_off_restores_stock(void)
{
    printf("T8 m7c_off restores stock MPU/cache state\n");
    reset();
    uint32_t rasr12 = m.mpu[12].rasr;
    int rc = m7c_on(&hw, M7C_TARGET_N3_0900, QUIET_BASE, QUIET_LEN);
    CHECK(rc == M7C_OK, "m7c_on rc=%d", rc);
    m7c_off(&hw);
    CHECK((m.ccr & M7C_CCR_DC) == 0u, "CCR.DC still set");
    CHECK((m.mpu[13].rasr & M7C_RASR_EN) == 0u, "region 13 still enabled");
    CHECK(m.rnr == 12u, "RNR left at %u", m.rnr);
    CHECK(m.mpu[12].rasr == rasr12, "R12 was modified");
    CHECK(m.irq_depth == 0, "interrupts left masked");
    /* nothing dirty survived: a fresh enable must not write anything back */
    uint32_t wb = m.writebacks;
    rc = m7c_on(&hw, M7C_TARGET_N3_0900, QUIET_BASE, QUIET_LEN);
    CHECK(rc == M7C_OK, "second m7c_on rc=%d", rc);
    m7c_off(&hw);
    CHECK(m.writebacks == wb, "second cycle wrote back %u line(s)", m.writebacks - wb);
}

static void t9_window_boundaries(void)
{
    printf("T9 the mapped window is exactly [0x73340000, 0x733c0000)\n");
    reset();
    int rc = m7c_on(&hw, M7C_TARGET_N3_0900, QUIET_BASE, QUIET_LEN);
    CHECK(rc == M7C_OK, "m7c_on rc=%d", rc);
    /* first and last byte of the window are ours */
    CHECK(region_for(QUIET_BASE) == 13, "first byte region %d", region_for(QUIET_BASE));
    CHECK(region_for(QUIET_BASE + QUIET_LEN - 1u) == 13,
          "last byte region %d", region_for(QUIET_BASE + QUIET_LEN - 1u));
    CHECK(addr_cacheable(QUIET_BASE), "first byte not cacheable");
    CHECK(addr_cacheable(QUIET_BASE + QUIET_LEN - 1u), "last byte not cacheable");
    /* the bytes either side fall through to R12 (non-cacheable) */
    CHECK(region_for(QUIET_BASE - 1u) == 12, "byte below window region %d",
          region_for(QUIET_BASE - 1u));
    CHECK(!addr_cacheable(QUIET_BASE - 1u), "byte below the window became cacheable");
    CHECK(!addr_cacheable(QUIET_BASE + QUIET_LEN), "byte above the window became cacheable");
    /* and the whole span is ours, including the last ring word and the frame buffer */
    CHECK(addr_cacheable(QUIET_BASE + RING_BYTES - 4u), "last ring word not cacheable");
    CHECK(addr_cacheable(FB_ADDR), "frame buffer not cacheable");
    m7c_off(&hw);
}

static void t10_ring_arithmetic(void)
{
    printf("T10 ring + frame buffer arithmetic the hook's compile-time checks enforce\n");
    /* One subframe is 15,360 complex sample pairs x 8 B (2 lanes x [I:s16,Q:s16]). */
    CHECK(SUBFRAME == 15360u * 8u, "subframe = %u, expected 122,880", (unsigned)SUBFRAME);
    /* bw=4: 15.36 MSPS x 2 lanes x 8 B = 122,880 B/ms -> 4 subframes = 4 ms.
     * bw=5: 30.72 MSPS x 2 lanes x 8 B = 245,760 B/ms -> 4 subframes = 2 ms. */
    CHECK(SUBFRAME == 122880u, "bw=4 byte rate is 122,880 B/ms");
    CHECK(RING_BYTES == 4u * 122880u, "4 subframes = %u B", (unsigned)RING_BYTES);
    CHECK(RING_BYTES == 0x78000u, "ring = 0x%x, expected 0x78000", (unsigned)RING_BYTES);
    CHECK((RING_BYTES % SUBFRAME) == 0u, "ring must be whole subframes");
    /* ring + frame buffer fill the quiet window exactly */
    CHECK(RING_BYTES + FB_LEN == QUIET_LEN, "ring %u + fb %u != window %u",
          (unsigned)RING_BYTES, (unsigned)FB_LEN, (unsigned)QUIET_LEN);
    CHECK(FB_ADDR == 0x733b8000u, "frame buffer at 0x%08x", FB_ADDR);
    CHECK(FB_LEN == 0x8000u, "frame buffer = 0x%x, expected 32 KiB", (unsigned)FB_LEN);
    /* a fifth subframe does not fit, which is why the ring stops at four */
    CHECK(RING_BYTES + SUBFRAME > QUIET_LEN, "a 5th subframe would fit; revisit the size");
    /* and the frame buffer ends exactly at the window end */
    CHECK(FB_ADDR >= QUIET_BASE && FB_ADDR + FB_LEN == QUIET_BASE + QUIET_LEN,
          "frame buffer escapes the window");
}

int main(void)
{
    printf("m7_cache model test (simulated 8 KiB 4-way D-cache, 32-byte lines, 16-region MPU)\n");
    t1_invalidate_before_enable();
    t2_clean_then_disable_flushes();
    t3_outside_never_cached();
    t4_target_gate();
    t5_stock_cacheable_interlock();
    t6_dma_invisible_until_invalidate();
    t7_region_priority();
    t8_off_restores_stock();
    t9_window_boundaries();
    t10_ring_arithmetic();
    if (failures) {
        printf("m7_cache model test: %d FAILURE(S)\n", failures);
        return 1;
    }
    printf("m7_cache model test: ALL PASS (model only — not evidence about the real core)\n");
    return 0;
}
