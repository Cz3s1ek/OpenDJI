/*
 * m7_cache.h — Cortex-M7 D-cache window management for the AP hook.
 *
 * Header-only and free of any hardware dependency: every register access goes through
 * struct m7_cache_hw, so the same sequence can be run against the real core
 * (s2_ap_hook.c) or against a simulated cache + MPU + backing store (test_m7_cache.c).
 *
 * The mechanism is the one described in findings/sdr/tinkerglass-4ant-20mhz.md (P2/P3):
 * map one window as write-back cacheable Normal memory in an MPU region that outranks
 * the hook's non-cacheable SHARERAM window (R12), turn the core's D-cache on only for
 * the duration of the command, do maintenance by set/way, and on exit clean, disable and
 * drop the region so stock sees exactly the state it booted with.
 *
 * Four safety properties are enforced here rather than trusted:
 *   1. the window must be a naturally aligned power of two >= 32 B, so it can be
 *      expressed by one MPU region with no sub-regions and no over-coverage;
 *   2. the window must lie inside a range that our own static analysis of the stock
 *      images found free of SHARERAM constants (m7c_range_ok), and the R13 plan must
 *      cover it *exactly* (m7c_plan returns M7C_ERR_ALIGN otherwise);
 *   3. no other enabled MPU region that overlaps the window may be cacheable
 *      (m7c_overlap_cacheable) — that region's memory would silently become cached
 *      behind the back of whatever DMA owns it;
 *   4. and because turning CCR.DC on is a core-wide act, no cacheable region anywhere
 *      is tolerated either (m7c_stock_cacheable): stock code would allocate lines for
 *      memory it hands to a DMA and has no reason to clean.
 *
 * (3) is checked first so the log names the specific hazard; (4) subsumes it and is
 * what actually keeps a shipped unit safe today.
 */
#ifndef ODJI_M7_CACHE_H
#define ODJI_M7_CACHE_H

#include <stdint.h>

/* Cortex-M7 MPU / SCB registers (ARMv7-M). */
#define M7C_MPU_RNR    0xe000ed98u
#define M7C_MPU_RBAR   0xe000ed9cu
#define M7C_MPU_RASR   0xe000eda0u
#define M7C_MPU_TYPE   0xe000ed90u
#define M7C_SCB_CCR    0xe000ed14u
#define M7C_SCB_CCSIDR 0xe000ed80u
#define M7C_SCB_CSSELR 0xe000ed84u
#define M7C_SCB_DCIMVAC 0xe000ef5cu
#define M7C_SCB_DCISW  0xe000ef60u
#define M7C_SCB_DCCMVAC 0xe000ef68u
#define M7C_SCB_DCCISW 0xe000ef74u

#define M7C_CCR_DC     (1u << 16)

/* The hook already owns R12 for the non-cacheable SHARERAM window.  Stock uses
 * R0..R11 (live-verified n_used=12 on N3 0900 and G3 1400), so 13..15 are free. */
#define M7C_REGION_ID  13u
#define M7C_REGION_RESTORE 12u

/* RASR bits. */
#define M7C_RASR_XN      (1u << 28)
#define M7C_RASR_AP_RW   (3u << 24)
#define M7C_RASR_TEX_WBWA (1u << 19)   /* TEX=001 */
#define M7C_RASR_C       (1u << 17)
#define M7C_RASR_B       (1u << 16)
#define M7C_RASR_EN      (1u << 0)

/* Status.  Positive values are refusals; the caller must fall back, never guess. */
#define M7C_OK                    0
#define M7C_ERR_ALIGN            -1   /* not a power-of-two aligned window */
#define M7C_ERR_RANGE            -2   /* window not inside a proven-quiet range */
#define M7C_ERR_OVERLAP          -3   /* a cacheable stock region overlaps the window */
#define M7C_ERR_STOCK_CACHEABLE  -4   /* a cacheable stock region exists anywhere */
#define M7C_ERR_BUSY             -5   /* on() without off() */

/* The one window our static analysis found quiet on N3 0900: 0x73340000..0x733bffff.
 * 512 KiB.  One RXDFE subframe is 122,880 B (15,360 sample pairs x 8 B), so the
 * window is 4 subframes plus a 32 KiB frame buffer — see sdr/s2_ap_hook.c for the
 * arithmetic and findings/sdr/m7-dcache.md §2 for the evidence. */
#define M7C_QUIET_BASE 0x73340000u
#define M7C_QUIET_LEN  0x00080000u
#define M7C_SUBFRAME   122880u

/* Targets, for m7c_range_ok(). */
#define M7C_TARGET_N3_0900  0
#define M7C_TARGET_G3_1400  1
#define M7C_TARGET_G3_1600  2

struct m7_cache_hw {
    void     (*wr)(uint32_t addr, uint32_t val);
    uint32_t (*rd)(uint32_t addr);
    void     (*barrier)(void);       /* dsb sy ; isb sy */
    void     (*irq_off)(void);       /* cpsid i */
    void     (*irq_on)(void);        /* cpsie i */
};

/* ---- pure helpers ---------------------------------------------------------- */

static inline uint32_t m7c_log2_u32(uint32_t v)
{
    uint32_t n = 0u;
    while (v > 1u) { v >>= 1; n++; }
    return n;
}

/* 1 if len is a multiple of 32, base is 32-byte aligned and the range does not wrap. */
static inline int m7c_window_valid(uint32_t base, uint32_t len)
{
    if (len < 32u || (len & 31u) != 0u) return 0;
    if ((base & 31u) != 0u) return 0;
    if (base + len < base) return 0;          /* wraps */
    return 1;
}

/* Work out the MPU region that covers [base, base+len) exactly, using sub-regions.
 *
 * A 1 MiB region with 128 KiB sub-regions can cover M7C_QUIET_BASE..+M7C_QUIET_LEN
 * (0x73340000..0x733bffff, the only quiet window we found on N3) without also mapping
 * the two stock I/Q blocks below it or the DSP/CP structures above it, because the
 * disabled sub-regions simply fall through to the lower-priority non-cacheable
 * SHARERAM region.  Over-coverage is the thing that kills a cached ring — the
 * third-party branch caches 80 % of its ring and none of its output buffer by
 * accident — so the plan is exact or it fails.
 *
 * On success *rlen is the power-of-two region size, *rbase its aligned base and *srd
 * the sub-region disable mask. */
static inline int m7c_plan(uint32_t base, uint32_t len,
                           uint32_t *rbase, uint32_t *rlen, uint32_t *srd)
{
    uint32_t R;
    if (!m7c_window_valid(base, len)) return M7C_ERR_ALIGN;
    for (R = 32u; ; R <<= 1) {
        uint32_t sub = R >> 3;                       /* sub-region size */
        uint32_t rb  = base & ~(R - 1u);
        if (sub >= 32u && (base & (sub - 1u)) == 0u && (len & (sub - 1u)) == 0u &&
            base + len <= rb + R) {
            uint32_t i, m = 0u;
            for (i = 0u; i < 8u; i++) {
                uint32_t s = rb + i * sub;
                if (s < base || s + sub > base + len) m |= 1u << i;
            }
            *rbase = rb; *rlen = R; *srd = m;
            return M7C_OK;
        }
        if (R == 0x80000000u) break;
    }
    return M7C_ERR_ALIGN;
}

/* RASR for a write-back, write-allocate Normal region: XN=1 (we never execute it),
 * AP=3 (RW), TEX=001 C=1 B=1 S=0, SRD as planned, SIZE=log2(rlen)-1, EN=1.
 * 1 MiB with sub-regions 0,1,6,7 off is 0x130bc327. */
static inline uint32_t m7c_rasr(uint32_t rlen, uint32_t srd)
{
    uint32_t size = m7c_log2_u32(rlen) - 1u;
    return M7C_RASR_XN | M7C_RASR_AP_RW | M7C_RASR_TEX_WBWA |
           M7C_RASR_C | M7C_RASR_B | ((srd & 0xffu) << 8) |
           ((size & 0x1fu) << 1) | M7C_RASR_EN;
}

/* True if a RASR describes Normal memory that this core may cache:
 * TEX=000 with C=1, or TEX=001 with C=1.  Device/strongly-ordered never are. */
static inline int m7c_rasr_cacheable(uint32_t rasr)
{
    uint32_t tex = (rasr >> 19) & 7u;
    uint32_t c   = (rasr >> 17) & 1u;
    return (c != 0u) && (tex == 0u || tex == 1u);
}

/* Region size in bytes from a RASR SIZE field (SIZE=31 would be 4 GiB, clamped). */
static inline uint32_t m7c_rasr_size(uint32_t rasr)
{
    uint32_t size = (rasr >> 1) & 0x1fu;
    return (size >= 31u) ? 0x80000000u : (1u << (size + 1u));
}

/* 1 if [base,base+len) is inside [lo,lo+span). */
static inline int m7c_within(uint32_t base, uint32_t len, uint32_t lo, uint32_t span)
{
    return (base >= lo) && (base + len <= lo + span) && (base + len >= base);
}

/* Is [base,base+len) a window we are willing to cache on this target?
 *
 * N3 0900: yes, but only inside [M7C_QUIET_BASE, M7C_QUIET_BASE+M7C_QUIET_LEN), i.e.
 * [0x73340000, 0x733c0000).  That 512 KiB is the only part of the 4 MiB SHARERAM
 * aperture that no stock image refers to:
 *   - L1C programs two 4-descriptor I/Q blocks at 0x73200000 and 0x73280000, each
 *     4 x 122,880 B (one bw=4 subframe), i.e. 0x73200000..0x732f7fff (see
 *     findings/sdr/m7-dcache.md);
 *   - the AP has a bounded copy into [0x73200000, 0x73340000) ("im read");
 *   - CP uses 0x733c6000 and 0x733c9610, DSP uses 0x733e0000..0x733f4800;
 *   - L1C's own structures sit at 0x731d0000..0x731d7fff, just below the dump area.
 * Nothing else in the window is claimed by a constant we could find.  This is evidence
 * of absence, not proof: a DMA source loaded from a table can still write there.  That
 * is why the ring move is a correctness fix that stands on its own and why the bench
 * probe (sdr/quiet_window_probe.py) samples the window before anything is cached.
 *
 * G3 1400 and G3 1600: the M7 images in the archive are PRAK/TBIE encrypted and
 * decrypted only on-device, so no G3 image can be analysed for constants.  The bench
 * probe settled it empirically instead: on Goggles 3 (e3t_zv902, fw 01.00.1600,
 * 2026-12-15) the quiet window held across 30 samples while stock's HARQRAM0 I/Q
 * blocks kept moving (positive control), so only the 1600 target is eligible.
 * The probe verdict is per-unit evidence, not a proof for every G3 image; the run-time
 * overlap checks cannot establish whether another firmware uses the window. */
static inline int m7c_range_ok(uint32_t target, uint32_t base, uint32_t len)
{
    uint32_t rb, rl, srd;
    if (!m7c_window_valid(base, len)) return M7C_ERR_ALIGN;
    if (target == M7C_TARGET_N3_0900 ||
        target == M7C_TARGET_G3_1600) {
        if (!m7c_within(base, len, M7C_QUIET_BASE, M7C_QUIET_LEN)) return M7C_ERR_RANGE;
        return m7c_plan(base, len, &rb, &rl, &srd);
    }
    (void)base; (void)len;
    return M7C_ERR_RANGE;
}

/* ---- MPU / cache sequence -------------------------------------------------- */

/* One maintenance operation on every line of the cache, by set and way.  Reading
 * CCSIDR is what makes this independent of the 8 KiB/4-way geometry; it is also why
 * this is 256 register writes instead of one per 32-byte line of the window. */
static inline void m7c_all(const struct m7_cache_hw *hw, uint32_t reg)
{
    uint32_t id, sets, ways, s, w;
    hw->wr(M7C_SCB_CSSELR, 0u);
    hw->barrier();
    id   = hw->rd(M7C_SCB_CCSIDR);
    sets = (id >> 13) & 0x7fffu;
    ways = (id >> 3) & 0x3ffu;
    for (s = 0u; s < sets; s++)
        for (w = 0u; w < ways; w++)
            hw->wr(reg, (s << 5) | (w << 30));
    hw->barrier();
}

/* Invalidate every line, no writeback.  Safe only when this core has no dirty data;
 * used before a frame so the DMA's writes are visible instead of a stale line. */
static inline void m7c_invalidate_all(const struct m7_cache_hw *hw)
{
    m7c_all(hw, M7C_SCB_DCISW);
}

/* Clean (write back) and invalidate every line.  Used on exit. */
static inline void m7c_clean_invalidate_all(const struct m7_cache_hw *hw)
{
    m7c_all(hw, M7C_SCB_DCCISW);
}

/* Clean [addr, addr+len) so a DMA master (the USB controller) sees it. */
static inline void m7c_clean_span(const struct m7_cache_hw *hw, uint32_t addr, uint32_t len)
{
    uint32_t a = addr & ~31u, end = addr + len;
    for (; a < end; a += 32u) hw->wr(M7C_SCB_DCCMVAC, a);
    hw->barrier();
}

/* Which enabled MPU region other than ours is cacheable *and* overlaps
 * [base,base+len)?
 *
 * Returns 0 for none, or region number + 1.  This is the named interlock: a
 * cacheable region over the window means that memory would be cached behind the
 * back of whatever DMA owns it, and the DMA would have no reason to clean.  A
 * region with sub-regions disabled is treated as fully overlapping (conservative:
 * it can only refuse more, never less). */
static inline int m7c_overlap_cacheable(const struct m7_cache_hw *hw,
                                        uint32_t base, uint32_t len)
{
    uint32_t r;
    for (r = 0u; r < 16u; r++) {
        uint32_t rasr, rbase, rsize;
        if (r == M7C_REGION_ID) continue;
        hw->wr(M7C_MPU_RNR, r);
        hw->barrier();
        rasr = hw->rd(M7C_MPU_RASR);
        if ((rasr & M7C_RASR_EN) == 0u) continue;
        if (!m7c_rasr_cacheable(rasr)) continue;
        rbase = hw->rd(M7C_MPU_RBAR) & ~0x1fu;
        rsize = m7c_rasr_size(rasr);
        if (rbase < base + len && base < rbase + rsize) return (int)r + 1;
    }
    return 0;
}

/* Which enabled MPU region other than ours describes cacheable Normal memory?
 *
 * Returns 0 for none, or region number + 1.  Deliberately not limited to regions that
 * overlap the window: turning CCR.DC on is a core-wide act, so a cacheable stock region
 * *anywhere* would start allocating lines for memory stock hands to a DMA, and stock
 * would have no reason to clean it.  If this trips, the hook refuses and says which
 * region; widening it needs the real MPU table for that firmware. */
static inline int m7c_stock_cacheable(const struct m7_cache_hw *hw)
{
    uint32_t r;
    for (r = 0u; r < 16u; r++) {
        uint32_t rasr;
        if (r == M7C_REGION_ID) continue;
        hw->wr(M7C_MPU_RNR, r);
        hw->barrier();
        rasr = hw->rd(M7C_MPU_RASR);
        if ((rasr & M7C_RASR_EN) == 0u) continue;
        if (m7c_rasr_cacheable(rasr)) return (int)r + 1;
    }
    return 0;
}

/* Map the window, invalidate, then enable the cache.
 *
 * Invalidate *before* enabling: the contents of a disabled D-cache are undefined, so a
 * line that happens to be valid and stale must not be able to satisfy a read of memory
 * the DMA has since overwritten.
 *
 * Returns M7C_OK or a negative refusal with the MPU/cache left exactly as found. */
static inline int m7c_on(const struct m7_cache_hw *hw, uint32_t target,
                         uint32_t base, uint32_t len)
{
    uint32_t rb, rl, srd;
    int rc = m7c_range_ok(target, base, len);
    if (rc != M7C_OK) return rc;
    rc = m7c_plan(base, len, &rb, &rl, &srd);
    if (rc != M7C_OK) return rc;
    if (m7c_overlap_cacheable(hw, base, len) != 0) return M7C_ERR_OVERLAP;
    if (m7c_stock_cacheable(hw) != 0) return M7C_ERR_STOCK_CACHEABLE;

    hw->irq_off();
    hw->wr(M7C_MPU_RNR, M7C_REGION_ID);
    hw->wr(M7C_MPU_RBAR, rb | 0x10u | M7C_REGION_ID);   /* VALID=1 selects the region */
    hw->wr(M7C_MPU_RASR, m7c_rasr(rl, srd));
    hw->barrier();
    if ((hw->rd(M7C_SCB_CCR) & M7C_CCR_DC) == 0u) {
        m7c_invalidate_all(hw);
        hw->wr(M7C_SCB_CCR, hw->rd(M7C_SCB_CCR) | M7C_CCR_DC);
        hw->barrier();
    }
    hw->irq_on();
    return M7C_OK;
}

/* Clean, disable, drop the region: back to what stock booted with.
 *
 * Order matters.  Clean while still enabled (so nothing is left dirty in a cache that
 * is about to stop being coherent), then clear CCR.DC, then drop the region.  Stock
 * never sees a mapped window after this returns. */
static inline void m7c_off(const struct m7_cache_hw *hw)
{
    hw->irq_off();
    if ((hw->rd(M7C_SCB_CCR) & M7C_CCR_DC) != 0u) {
        m7c_clean_invalidate_all(hw);
        hw->wr(M7C_SCB_CCR, hw->rd(M7C_SCB_CCR) & ~M7C_CCR_DC);
        hw->barrier();
    }
    hw->wr(M7C_MPU_RNR, M7C_REGION_ID);
    hw->wr(M7C_MPU_RASR, 0u);                             /* region gone */
    hw->wr(M7C_MPU_RNR, M7C_REGION_RESTORE);
    hw->barrier();
    hw->irq_on();
}

#endif /* ODJI_M7_CACHE_H */
