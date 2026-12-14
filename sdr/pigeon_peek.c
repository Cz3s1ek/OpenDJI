/*
 * pigeon_peek.c — Freestanding ARMv7 (Pigeon Linux) client for the read-only
 * RTA7 mailbox hook at 0x0F800000.
 *
 * Usage on Pigeon:
 *   pigeon_peek <addr_hex> <words> [raw_outfile]
 */

typedef unsigned char u8;
typedef unsigned int u32;
typedef int i32;

#define SYS_write       4
#define SYS_open        5
#define SYS_close       6
#define SYS_mmap2       192
#define SYS_munmap      91
#define SYS_nanosleep   162
#define SYS_exit_group  248

#define O_RDWR    2
#define O_CREAT   0100
#define O_TRUNC   01000
#define O_SYNC    04010000
#define PROT_RW   3
#define MAP_SHARED 1

#define MB_PHYS   0x0F800000U
#define MB_SIZE   0x00030000U /* 4KB mailbox + 188KB output (fits 184,320 B atomic capture) */
#define RING_PHYS 0x0F000000U
#define HALF_BYTES 46080U
#define MB_MAGIC  0x50494732U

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

static u32 xstrlen(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
static void out_str(const char *s) { sc3(SYS_write, 1, (i32)s, (i32)xstrlen(s)); }
static void out_hex32(u32 v) {
    static const char h[] = "0123456789abcdef";
    char b[8];
    for (int i = 0; i < 8; i++) b[7 - i] = h[(v >> (i * 4)) & 0xf];
    sc3(SYS_write, 1, (i32)b, 8);
}

static u32 parse_u32(const char *s) {
    u32 v = 0;
    int base = 10;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = 16; s += 2; }
    while (*s) {
        char c = *s++;
        u32 d;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (base == 16 && c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
        else if (base == 16 && c >= 'A' && c <= 'F') d = (u32)(c - 'A' + 10);
        else break;
        v = v * (u32)base + d;
    }
    return v;
}

int c_main(int argc, char **argv) {
    if (argc < 3) {
        out_str("usage: pigeon_peek <0xaddr> <words> [outfile]\n");
        return 1;
    }
    u32 addr = parse_u32(argv[1]);
    u32 words = parse_u32(argv[2]);
    u32 cmd = 1U;
    u32 burst_n = 0U;
    if (words == 46080U) {
        cmd = 2U; /* CMD_CAP_184K atomic full RXDFE buffer capture */
    } else if (words > 100000U && words <= 100128U) {
        cmd = 3U; /* CMD_BURST: capture (words - 100000) consecutive 1.5ms IQ8 halves to RING_PHYS */
        burst_n = words - 100000U;
    } else if (words == 0 || words > 4096U) {
        out_str("words must be 1..4096, 46080, or 100001..100064\n");
        return 1;
    }

    i32 fd = sc3(SYS_open, (i32)"/dev/mem", O_RDWR | O_SYNC, 0);
    if (fd < 0) { out_str("open /dev/mem failed\n"); return 2; }

    i32 map = sc6(SYS_mmap2, 0, MB_SIZE, PROT_RW, MAP_SHARED, fd, (i32)(MB_PHYS >> 12));
    if (map < 0 && map > -4096) { out_str("mmap2 failed\n"); return 3; }

    volatile u32 *mb = (volatile u32 *)(u32)map;
    volatile u32 *out = (volatile u32 *)((u32)map + 0x1000U);

    if (mb[1] != MB_MAGIC) {
        out_str("bad magic: "); out_hex32(mb[1]); out_str("\n");
        return 4;
    }

    mb[3] = addr;
    mb[4] = burst_n ? burst_n : words;
    __asm__ volatile("dsb sy" ::: "memory");
    mb[2] = cmd;
    __asm__ volatile("dsb sy" ::: "memory");

    struct timespec ts = {0, 5000000}; /* 5 ms */
    int done = 0;
    for (int i = 0; i < 600; i++) {
        if (mb[2] == 0U) { done = 1; break; }
        sc3(SYS_nanosleep, (i32)&ts, 0, 0);
    }
    if (!done) {
        out_str("timeout waiting for RTA7\n");
        return 5;
    }

    if (burst_n) {
        u32 got = mb[5];
        u32 total_bytes = got * HALF_BYTES;
        out_str("BURST got="); out_hex32(got);
        out_str(" wait="); out_hex32(mb[6]);
        out_str(" to="); out_hex32(mb[7]); out_str("\n");
        if (argc >= 4 && got > 0) {
            u32 rsz = (total_bytes + 4095U) & ~4095U;
            i32 rmap = sc6(SYS_mmap2, 0, (i32)rsz, PROT_RW, MAP_SHARED, fd, (i32)(RING_PHYS >> 12));
            if (rmap < 0 && rmap > -4096) { out_str("ring mmap2 failed\n"); return 7; }
            i32 ofd = sc3(SYS_open, (i32)argv[3], O_RDWR | O_CREAT | O_TRUNC, 0644);
            if (ofd < 0) { out_str("open outfile failed\n"); return 6; }
            u32 off = 0;
            while (off < total_bytes) {
                u32 chunk = total_bytes - off;
                if (chunk > 65536U) chunk = 65536U;
                i32 wr = sc3(SYS_write, ofd, rmap + (i32)off, (i32)chunk);
                if (wr <= 0) break;
                off += (u32)wr;
            }
            sc3(SYS_close, ofd, 0, 0);
            sc3(SYS_munmap, rmap, (i32)rsz, 0);
        }
    } else if (argc >= 4) {
        i32 ofd = sc3(SYS_open, (i32)argv[3], O_RDWR | O_CREAT | O_TRUNC, 0644);
        if (ofd < 0) { out_str("open outfile failed\n"); return 6; }
        sc3(SYS_write, ofd, (i32)out, (i32)(words * 4U));
        sc3(SYS_close, ofd, 0, 0);
        out_str("OK "); out_hex32(addr); out_str(" -> "); out_str(argv[3]); out_str("\n");
    } else {
        for (u32 i = 0; i < words; i += 4) {
            out_hex32(addr + i * 4U); out_str(":");
            for (u32 j = 0; j < 4 && (i + j) < words; j++) {
                out_str(" "); out_hex32(out[i + j]);
            }
            out_str("\n");
        }
    }

    sc3(SYS_munmap, map, MB_SIZE, 0);
    sc3(SYS_close, fd, 0, 0);
    return 0;
}

__attribute__((naked)) void _start(void) {
    __asm__ volatile(
        "ldr r0, [sp]\n"
        "add r1, sp, #4\n"
        "bl c_main\n"
        "mov r7, #248\n"
        "svc #0\n"
    );
}
