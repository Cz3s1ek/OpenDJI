/*
 * pigeon_ddr_scan.c — Freestanding ARMv7 (Pigeon Linux) scanner for the 120 MiB
 * non-secure modem DDR window (0x08000000..0x0F7F0000).
 *
 * Reads two snapshots 100 ms apart of 16 words at each 64 KiB boundary and
 * reports every 64 KiB block whose contents changed (live DMA / I/Q / ICC).
 * Strictly read-only, zero RTA7 risk.
 */

typedef unsigned int u32;
typedef int i32;

#define SYS_write      4
#define SYS_open       5
#define SYS_close      6
#define SYS_mmap2      192
#define SYS_munmap     91
#define SYS_nanosleep  162
#define SYS_exit_group 248

#define O_RDONLY   0
#define O_SYNC     04010000
#define PROT_READ  1
#define MAP_SHARED 1

#define DDR_START  0x08000000U
#define DDR_BLOCKS 1920U /* 1920 * 64 KiB = 120 MiB (0x08000000..0x0F800000) */
#define STEP_BYTES 0x10000U

struct timespec { i32 tv_sec; i32 tv_nsec; };

static inline i32 sc3(i32 n, i32 a0, i32 a1, i32 a2) {
    register i32 r7 __asm__("r7") = n;
    register i32 r0 __asm__("r0") = a0;
    register i32 r1 __asm__("r1") = a1;
    register i32 r2 __asm__("r2") = a2;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r7), "r"(r1), "r"(r2) : "memory");
    return r0;
}

static inline i32 sc6(i32 n, i32 a0, i32 a1, i32 a2, i32 a3, i32 a4, i32 a5) {
    register i32 r7 __asm__("r7") = n;
    register i32 r0 __asm__("r0") = a0;
    register i32 r1 __asm__("r1") = a1;
    register i32 r2 __asm__("r2") = a2;
    register i32 r3 __asm__("r3") = a3;
    register i32 r4 __asm__("r4") = a4;
    register i32 r5 __asm__("r5") = a5;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r7), "r"(r1), "r"(r2), "r"(r3), "r"(r4), "r"(r5) : "memory");
    return r0;
}

static void out_str(const char *s) {
    u32 n = 0; while (s[n]) n++;
    sc3(SYS_write, 1, (i32)s, (i32)n);
}

static void out_hex32(u32 v) {
    static const char h[] = "0123456789abcdef";
    char b[8];
    for (int i = 0; i < 8; i++) b[7 - i] = h[(v >> (i * 4)) & 0xf];
    sc3(SYS_write, 1, (i32)b, 8);
}

static u32 snap1[DDR_BLOCKS * 4];
static u32 snap2[DDR_BLOCKS * 4];

static void take_snap(int fd, u32 *dst) {
    /* Map in 8 MiB chunks (128 blocks each) */
    const u32 chunk_sz = 0x800000U;
    for (u32 c = 0; c < DDR_BLOCKS / 128U; c++) {
        u32 phys = DDR_START + c * chunk_sz;
        i32 map = sc6(SYS_mmap2, 0, (i32)chunk_sz, PROT_READ, MAP_SHARED, fd, (i32)(phys >> 12));
        if (map < 0 && map > -4096) continue;
        volatile u32 *p = (volatile u32 *)(u32)map;
        for (u32 b = 0; b < 128U; b++) {
            u32 idx = (c * 128U + b) * 4U;
            u32 off = (b * STEP_BYTES) >> 2;
            dst[idx + 0] = p[off + 0];
            dst[idx + 1] = p[off + 1];
            dst[idx + 2] = p[off + 2];
            dst[idx + 3] = p[off + 3];
        }
        sc3(SYS_munmap, map, (i32)chunk_sz, 0);
    }
}

int c_main(void) {
    i32 fd = sc3(SYS_open, (i32)"/dev/mem", O_RDONLY | O_SYNC, 0);
    if (fd < 0) { out_str("open /dev/mem failed\n"); return 1; }

    take_snap(fd, snap1);
    struct timespec ts = {0, 150000000}; /* 150 ms */
    sc3(SYS_nanosleep, (i32)&ts, 0, 0);
    take_snap(fd, snap2);

    u32 changed = 0, nonzero = 0;
    for (u32 b = 0; b < DDR_BLOCKS; b++) {
        u32 idx = b * 4U;
        u32 a = snap1[idx], b1 = snap1[idx+1], c1 = snap1[idx+2], d1 = snap1[idx+3];
        u32 a2 = snap2[idx], b2 = snap2[idx+1], c2 = snap2[idx+2], d2 = snap2[idx+3];
        if ((a != 0xFFFFFFFFU && a != 0U) || (b1 != 0xFFFFFFFFU && b1 != 0U)) nonzero++;
        if (a != a2 || b1 != b2 || c1 != c2 || d1 != d2) {
            changed++;
            if (changed <= 60) {
                out_str("LIVE 0x"); out_hex32(DDR_START + b * STEP_BYTES);
                out_str(": "); out_hex32(a); out_str(" "); out_hex32(b1);
                out_str(" -> "); out_hex32(a2); out_str(" "); out_hex32(b2);
                out_str("\n");
            }
        }
    }
    out_str("DONE nonzero_blocks=0x"); out_hex32(nonzero);
    out_str(" changed_blocks=0x"); out_hex32(changed);
    out_str("\n");

    sc3(SYS_close, fd, 0, 0);
    return 0;
}

__attribute__((naked)) void _start(void) {
    __asm__ volatile(
        "bl c_main\n"
        "mov r7, #248\n"
        "svc #0\n"
    );
}
