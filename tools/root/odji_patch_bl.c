/* odji_patch_bl.c — freestanding aarch64 helper that flips the
 * `duss_event_send` call in libduml_frwk.so's `msg_send` path to
 * `duss_event_send_self`, inside a running dji_sys.
 *
 * Why: the 0x54/0x30 duss_event is registered on dji_sys's *local* host
 * 0x1c01. The 00/89 shell's msg_send calls duss_event_send (async router),
 * which returns -1007 for the self host. duss_event_send_self uses the
 * client's local msgq instead — exactly the missing loopback. The call site
 * is a direct `bl` in the library (not a PLT slot), so a 4-byte text patch
 * is enough; the helper restores the original instruction afterwards.
 *
 * The library is the one pulled from the same unit:
 *   duss_event_send       libduml_frwk.so @ 0x1942e0
 *   duss_event_send_self  libduml_frwk.so @ 0x1962b0
 *   msg_send call site    libduml_frwk.so @ 0x1a850c
 *   original instruction  0x97ffaf75  (bl 0x1942e0)
 *   self   instruction    0x97ffb769  (bl 0x1962b0)
 *
 * Build (no libc, no NDK):
 *   clang --target=aarch64-linux-gnu -O2 -static -nostdlib \
 *         -fno-stack-protector -fno-builtin -o odji_patch_bl odji_patch_bl.c
 *
 * Run on device as dji_services (via the 19/31 RCE), not as su:s0:
 *   foo;/data/local/tmp/odji_patch_bl $(pidof dji_sys) check
 *   foo;/data/local/tmp/odji_patch_bl $(pidof dji_sys) patch
 *   ... send the 00/89 msg_send ...
 *   foo;/data/local/tmp/odji_patch_bl $(pidof dji_sys) restore
 *
 * The helper refuses unless the current word matches the expected value, so a
 * different library build or a wrong base is a hard error, not a blind write.
 * Patching dji_sys text is a last-resort in-process call; the recovery kit is
 * in place and a physical power-cycle is the fallback if the service dies.
 */
typedef unsigned long u64;
typedef long i64;
typedef unsigned int u32;

#define SYS_ptrace 117
#define SYS_openat 56
#define SYS_read 63
#define SYS_write 64
#define SYS_close 57
#define SYS_exit 93
#define SYS_wait4 260
#define AT_FDCWD -100
#define PTRACE_PEEKTEXT 1
#define PTRACE_POKETEXT 4
#define PTRACE_ATTACH 16
#define PTRACE_DETACH 17

#define SITE_OFF 0x1a850cu
#define ORIG_WORD 0x97ffaf75u
#define SELF_WORD 0x97ffb769u
#define SELF_V2_WORD 0x97ffb799u

static long sys6(long n, long a, long b, long c, long d, long e, long f) {
    register long x8 __asm__("x8") = n;
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d;
    register long x4 __asm__("x4") = e;
    register long x5 __asm__("x5") = f;
    __asm__ volatile("svc 0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory", "cc");
    return x0;
}

static unsigned slen(const char *s) { unsigned n = 0; while (s[n]) n++; return n; }
static void puts_(const char *s) { sys6(SYS_write, 1, (long)s, slen(s), 0, 0, 0); }
static void puthex(u64 v) {
    char b[19]; b[0] = '0'; b[1] = 'x';
    for (int i = 0; i < 16; i++) {
        unsigned d = (unsigned)((v >> (60 - 4 * i)) & 0xf);
        b[2 + i] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
    }
    b[18] = 0;
    puts_(b);
}
static u64 parse_hex(const char **pp) {
    const char *p = *pp; u64 v = 0; int any = 0;
    while (*p == ' ' || *p == '\t') p++;
    while (1) {
        char c = *p; unsigned d;
        if (c >= '0' && c <= '9') d = (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (unsigned)(c - 'A' + 10);
        else break;
        v = (v << 4) | d; p++; any = 1;
    }
    *pp = p;
    return any ? v : ~0ULL;
}
static int contains(const char *hay, const char *needle) {
    for (unsigned i = 0; hay[i]; i++) {
        unsigned j = 0;
        while (needle[j] && hay[i + j] == needle[j]) j++;
        if (!needle[j]) return 1;
    }
    return 0;
}
static u64 find_site(long pid) {
    char path[64]; char p[64]; int n = 0;
    const char *pre = "/proc/"; const char *suf = "/maps";
    while (*pre) p[n++] = *pre++;
    u64 v = (u64)pid; char tmp[24]; int k = 0;
    if (!v) tmp[k++] = '0';
    while (v) { tmp[k++] = (char)('0' + (v % 10)); v /= 10; }
    while (k) p[n++] = tmp[--k];
    while (*suf) p[n++] = *suf++;
    p[n] = 0;
    for (int i = 0; i < 64; i++) path[i] = p[i];
    long fd = sys6(SYS_openat, AT_FDCWD, (long)path, 0, 0, 0, 0);
    if (fd < 0) { puts_("open /proc/<pid>/maps failed\n"); return 0; }
    static char buf[65536];
    long got = sys6(SYS_read, fd, (long)buf, sizeof(buf) - 1, 0, 0, 0);
    sys6(SYS_close, fd, 0, 0, 0, 0, 0);
    if (got <= 0) { puts_("read maps failed\n"); return 0; }
    buf[got] = 0;
    const char *line = buf;
    while (*line) {
        const char *e = line; while (*e && *e != '\n') e++;
        if (contains(line, "libduml_frwk.so")) {
            const char *q = line;
            u64 start = parse_hex(&q);
            if (q && *q == '-') q++;
            u64 end = parse_hex(&q);
            while (*q == ' ') q++;
            /* perms: need x */
            int exec = (q[0] && q[1] && q[2] && q[3] && q[2] == 'x');
            while (*q && *q != ' ') q++;
            while (*q == ' ') q++;
            u64 off = parse_hex(&q);
            if (start != ~0ULL && end != ~0ULL && off != ~0ULL &&
                end > start && exec && SITE_OFF >= off &&
                SITE_OFF < off + (end - start)) {
                return start + (SITE_OFF - off);
            }
        }
        line = (*e == '\n') ? e + 1 : e;
        if (!*line) break;
    }
    return 0;
}
static int wait_stop(long pid) {
    int st = 0;
    long r = sys6(SYS_wait4, pid, (long)&st, 0, 0, 0, 0);
    if (r < 0) return 0;
    return ((st & 0xff) == 0x7f);
}
static int pt(long req, long pid, u64 addr, u64 data) {
    return (int)sys6(SYS_ptrace, req, pid, (long)addr, (long)data, 0, 0);
}
void _start(void) {
    long *sp; __asm__ volatile("mov %0, sp" : "=r"(sp));
    int argc = (int)sp[0]; char **argv = (char **)&sp[1];
    if (argc < 3) {
        puts_("usage: odji_patch_bl <pid> check|patch|patch_v2|restore\n");
        sys6(SYS_exit, 2, 0, 0, 0, 0, 0);
    }
    long pid = 0; const char *a = argv[1];
    while (*a >= '0' && *a <= '9') { pid = pid * 10 + (*a - '0'); a++; }
    if (pid <= 0) { puts_("bad pid\n"); sys6(SYS_exit, 2, 0, 0, 0, 0, 0); }
    u64 site = find_site(pid);
    if (!site) { puts_("libduml_frwk.so executable mapping not found\n"); sys6(SYS_exit, 3, 0, 0, 0, 0, 0); }
    puts_("site="); puthex(site); puts_("\n");
    if (pt(PTRACE_ATTACH, pid, 0, 0) != 0) { puts_("PTRACE_ATTACH failed (SELinux/ptrace?)\n"); sys6(SYS_exit, 4, 0, 0, 0, 0, 0); }
    if (!wait_stop(pid)) { puts_("tracee did not stop\n"); pt(PTRACE_DETACH, pid, 0, 0); sys6(SYS_exit, 5, 0, 0, 0, 0, 0); }
    u64 cur = (u64)pt(PTRACE_PEEKTEXT, pid, site, 0);
    puts_("current="); puthex(cur); puts_("\n");
    const char *mode = argv[2];
    u64 want = 0;
    if (contains(mode, "check")) {
        want = 0;
    } else if (contains(mode, "restore")) {
        if ((u32)cur != SELF_WORD && (u32)cur != SELF_V2_WORD) { puts_("refusing restore: not a patched word\n"); want = 1; }
        else want = ORIG_WORD;
    } else if (contains(mode, "patch_v2")) {
        if ((u32)cur != ORIG_WORD) { puts_("refusing patch_v2: unexpected original\n"); want = 1; }
        else want = SELF_V2_WORD;
    } else if (contains(mode, "patch")) {
        if ((u32)cur != ORIG_WORD) { puts_("refusing patch: unexpected original\n"); want = 1; }
        else want = SELF_WORD;
    } else {
        puts_("unknown mode\n"); want = 1;
    }
    if (want && want != 1) {
        if (pt(PTRACE_POKETEXT, pid, site, want) != 0) puts_("PTRACE_POKETEXT failed\n");
        else { puts_("wrote="); puthex(want); puts_("\n"); }
    }
    pt(PTRACE_DETACH, pid, 0, 0);
    sys6(SYS_exit, want == 1 ? 6 : 0, 0, 0, 0, 0, 0);
}
