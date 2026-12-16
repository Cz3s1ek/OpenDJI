/*
 * s2_usb_bench.c — freestanding aarch64 bulk-IN throughput probe for the
 * Sparrow2 `usb0bulk10` pipe (2ca3:1020, iface 10, ep 0x0b OUT / 0x8b IN).
 *
 * This exists to answer one question with numbers instead of opinions:
 *
 *   is the 25 MB/s wall a *per-transfer* cost (USB scheduling / one request
 *   slot) or a *per-byte* cost (memcpy out of uncached SHARERAM)?
 *
 * It answers it by sweeping the two independent levers:
 *
 *   --depth N   how many bulk-IN URBs are in flight at once (1..32)
 *   --chunk S   how many bytes each URB asks for (4 KiB .. 1 MiB)
 *
 * If throughput rises with --depth, the pipe was idle waiting for the host
 * and the fix is host-side.  If it rises with --chunk but not --depth, the
 * cost is per transfer and the fix is fewer, bigger transfers.  If neither
 * moves it, the cost is per byte and the fix is zero-copy or cacheable
 * memory.  All three outcomes are actionable; see
 * findings/sdr/m7-usb-throughput.md.
 *
 * Build (cross, matches sdr/build.sh's aarch64 flags):
 *   clang --target=aarch64-linux-gnu -mcpu=cortex-a53 -O2 -Wall -Wextra \
 *     -fno-stack-protector -nostdlib -nostdinc -fno-builtin -static \
 *     -Wl,--build-id=none -Wl,-z,noseparate-code -Wl,-z,max-page-size=4096 \
 *     -o s2_usb_bench s2_usb_bench.c
 *
 * Usage:
 *   s2_usb_bench --dev /dev/bus/usb/002/005 --mode bench
 *   s2_usb_bench --dev ... --mode streamraw --bytes 0x800000 --chunk 1048576
 *   s2_usb_bench --dev ... --mode streamraw --bytes 0x800000 --depth 8
 *
 * The device node must be writable (root) and nothing else may hold the
 * interface: stop s2_sdr_daemon first.
 *
 * KNOWN LIMITATION (2026-12-15, findings/sdr/m7-usb-throughput.md §12): when a
 * run breaks out of its reap loop on a URB error *before* the hook has sent the
 * full payload, the host stops draining and the hook is left blocked device-side
 * in DEV_WRITE waiting for TX-pool space; the endpoint then reads rc=-71/-75 on
 * the next open and only a full s2_ap_bringup.py recovers it.  For multi-run
 * depth/chunk sweeps prefer `s2_usb3_ctl bench-async` / `streamraw … async`,
 * whose async_cancel() discards outstanding URBs and which drains the payload to
 * completion, so the hook is never left mid-write.  This tool is fine for single
 * runs that complete the full payload.
 */

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long      u64;
typedef long               s64;
typedef unsigned long      size_t;

#define NULL ((void *)0)

/* Linux aarch64 syscalls */
#define SYS_ioctl         29
#define SYS_openat        56
#define SYS_close         57
#define SYS_write         64
#define SYS_exit_group    94
#define SYS_clock_gettime 113

#define AT_FDCWD          (-100)
#define O_RDWR            2
#define CLOCK_MONOTONIC   1

/* usbdevice_fs.h */
#define USBDEVFS_BULK             0xc0185502UL
#define USBDEVFS_SUBMITURB        0x8038550aUL
#define USBDEVFS_DISCARDURB       0x0000550bUL
#define USBDEVFS_REAPURB          0x4008550cUL
#define USBDEVFS_CLAIMINTERFACE   0x8004550fUL
#define USBDEVFS_RELEASEINTERFACE 0x80045510UL
#define USBDEVFS_URB_TYPE_BULK    3u

struct usbdevfs_bulktransfer {
    u32 ep;
    u32 len;
    u32 timeout;
    u32 _pad;
    void *data;
};

struct usbdevfs_urb {
    u8   type;
    u8   endpoint;
    int  status;
    u32  flags;
    void *buffer;
    int  buffer_length;
    int  actual_length;
    int  start_frame;
    int  number_of_packets;
    int  error_count;
    u32  signr;
    void *usercontext;
};

struct timespec { s64 tv_sec; s64 tv_nsec; };

#define IFACE_BULK10  10u
#define EP_OUT        0x0bu
#define EP_IN         0x8bu

#define ODJI_MAGIC    0x494a444fu
#define CMD_READ_MEM  4u
#define CMD_BENCH_TX  6u
#define CMD_IQ_STREAM_RAW 13u
#define CMD_IQ_DEMOD_S8   15u
#define ODJI_ERR_DCACHE_REFUSED 0xe0000005u
#define ODJI_M7C_FLAG        0x02000000u  /* a3 bit 25: ask the M7 to cache the ring window */

#define MAX_DEPTH     32u
#define MAX_CHUNK     (1024u * 1024u)

/* ---- syscall shims (no libc) -------------------------------------------- */

static inline s64 sc1(s64 n, s64 a)
{
    register s64 x0 __asm__("x0") = a;
    register s64 x8 __asm__("x8") = n;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory");
    return x0;
}

static inline s64 sc3(s64 n, s64 a, s64 b, s64 c)
{
    register s64 x0 __asm__("x0") = a;
    register s64 x1 __asm__("x1") = b;
    register s64 x2 __asm__("x2") = c;
    register s64 x8 __asm__("x8") = n;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x8) : "memory");
    return x0;
}

static s64 sys_open(const char *p, int flags)
{
    return sc3(SYS_openat, AT_FDCWD, (s64)(u64)p, flags);
}

static s64 sys_close(int fd)          { return sc1(SYS_close, fd); }
static s64 sys_ioctl(int fd, u64 req, void *arg)
{
    return sc3(SYS_ioctl, fd, (s64)req, (s64)(u64)arg);
}

static s64 sys_write(int fd, const void *b, size_t n)
{
    return sc3(SYS_write, fd, (s64)(u64)b, (s64)n);
}

static s64 now_us(void)
{
    struct timespec ts;
    sc3(SYS_clock_gettime, CLOCK_MONOTONIC, (s64)(u64)&ts, 0);
    return ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

/* ---- tiny output helpers ------------------------------------------------ */

static void out_str(const char *s)
{
    size_t n = 0;
    while (s[n]) n++;
    sys_write(1, s, n);
}

static void out_u64(u64 v)
{
    char b[24];
    int i = 0;
    if (v == 0) { out_str("0"); return; }
    while (v && i < 23) { b[i++] = (char)('0' + (v % 10)); v /= 10; }
    while (i--) sys_write(1, &b[i], 1);
}

static void die(const char *msg)
{
    out_str("ERROR: "); out_str(msg); out_str("\n");
    sc1(SYS_exit_group, 1);
}

/* ---- args --------------------------------------------------------------- */

struct opt {
    const char *dev;
    u32 depth;
    u32 chunk;
    u32 total;
    u32 mode;          /* 0 bench, 1 streamraw, 2 read, 3 ap8 */
    u32 ant, bw, tap;
    u32 a3;            /* ap8: word|tap<<8|invert<<16|decim<<24|m7c<<25 */
    u32 addr;
};

static int streq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static u32 parse_u(const char *s)
{
    u32 v = 0;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
        while (*s) {
            u32 d;
            char c = *s++;
            if (c >= '0' && c <= '9') d = (u32)(c - '0');
            else if (c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') d = (u32)(c - 'A' + 10);
            else break;
            v = v * 16 + d;
        }
    } else {
        while (*s >= '0' && *s <= '9') v = v * 10 + (u32)(*s++ - '0');
    }
    return v;
}

/* ---- buffers ------------------------------------------------------------ */

/* One buffer per slot, statically sized: 32 x 1 MiB = 32 MiB BSS.  The E3T
 * has plenty of RAM; this keeps the tool freestanding and allocation-free. */
static u8 g_buf[MAX_DEPTH][MAX_CHUNK] __attribute__((aligned(4096)));
static struct usbdevfs_urb g_urb[MAX_DEPTH];

/* Must match the AP hook's packed structs exactly (s2_ap_hook.c).  The response
 * header is 16 bytes; a 24-byte read would get a 16-byte short packet and fail. */
struct __attribute__((packed)) odji_req { u32 magic, cmd, a0, a1, a2, a3; };
struct __attribute__((packed)) odji_rsp { u32 magic, cmd, status, len; };

static int send_hdr(int fd, const struct opt *o, struct odji_rsp *rsp)
{
    struct odji_req req;
    struct usbdevfs_bulktransfer bt;
    u32 cmd;

    switch (o->mode) {
    case 1:  cmd = CMD_IQ_STREAM_RAW; break;
    case 2:  cmd = CMD_READ_MEM;      break;
    case 3:  cmd = CMD_IQ_DEMOD_S8;   break;
    default: cmd = CMD_BENCH_TX;      break;
    }

    req.magic = ODJI_MAGIC;
    req.cmd   = cmd;
    if (o->mode == 1) {
        req.a0 = o->total; req.a1 = o->ant; req.a2 = o->bw; req.a3 = o->tap;
    } else if (o->mode == 2) {
        req.a0 = o->addr;  req.a1 = o->total; req.a2 = 0; req.a3 = 0;
    } else if (o->mode == 3) {
        /* CMD_IQ_DEMOD_S8: a0=out bytes, a1=ant_mask, a2=bw, a3=word|tap<<8|
         * invert<<16|decim<<24|m7c<<25.  The M7 demods the window and streams
         * phase bytes; this is the ap8 route's command. */
        req.a0 = o->total; req.a1 = o->ant; req.a2 = o->bw; req.a3 = o->a3;
    } else {
        /* CMD_BENCH_TX: a0 = total bytes, a1 = source address (defaults to
         * the uncached SHARERAM ring when 0). */
        req.a0 = o->total; req.a1 = o->addr; req.a2 = 0; req.a3 = 0;
    }

    bt.ep = EP_OUT; bt.len = sizeof(req); bt.timeout = 2000;
    bt._pad = 0; bt.data = &req;
    if (sys_ioctl(fd, USBDEVFS_BULK, &bt) != (s64)sizeof(req)) return -1;

    /* Read the 16-byte response header, looping over short reads (the bulk
     * stream can deliver it in pieces); matches the daemon's bulk_read_exact. */
    {
        u32 got = 0;
        while (got < (u32)sizeof(*rsp)) {
            u32 rem = (u32)sizeof(*rsp) - got;
            s64 n;
            bt.ep = EP_IN; bt.len = rem; bt.timeout = 5000;
            bt._pad = 0; bt.data = (u8 *)rsp + got;
            n = sys_ioctl(fd, USBDEVFS_BULK, &bt);
            if (n < 0) return -1;
            if (n == 0) continue;
            got += (u32)n;
        }
    }
    if (rsp->magic != ODJI_MAGIC || rsp->cmd != cmd) return -1;
    return 0;
}

int c_main(int argc, char **argv)
{
    struct opt o;
    struct odji_rsp rsp;
    int fd;
    u32 i;

    o.dev = NULL; o.depth = 1; o.chunk = 65536u; o.total = 0x800000u;
    o.mode = 0; o.ant = 0x04u; o.bw = 0; o.tap = 1; o.addr = 0x731d8000u;
    o.a3 = ODJI_M7C_FLAG; /* ap8 default: D-cache window on, post-filter tap, word 0 */

    for (i = 1; i < (u32)argc; i++) {
        if (streq(argv[i], "--dev") && i + 1 < (u32)argc)        o.dev = argv[++i];
        else if (streq(argv[i], "--depth") && i + 1 < (u32)argc)  o.depth = parse_u(argv[++i]);
        else if (streq(argv[i], "--chunk") && i + 1 < (u32)argc)  o.chunk = parse_u(argv[++i]);
        else if (streq(argv[i], "--bytes") && i + 1 < (u32)argc)  o.total = parse_u(argv[++i]);
        else if (streq(argv[i], "--ant") && i + 1 < (u32)argc)    o.ant = parse_u(argv[++i]);
        else if (streq(argv[i], "--bw") && i + 1 < (u32)argc)     o.bw = parse_u(argv[++i]);
        else if (streq(argv[i], "--tap") && i + 1 < (u32)argc)    o.tap = parse_u(argv[++i]);
        else if (streq(argv[i], "--a3") && i + 1 < (u32)argc)     o.a3 = parse_u(argv[++i]);
        else if (streq(argv[i], "--addr") && i + 1 < (u32)argc)   o.addr = parse_u(argv[++i]);
        else if (streq(argv[i], "--mode") && i + 1 < (u32)argc) {
            const char *m = argv[++i];
            o.mode = streq(m, "streamraw") ? 1u : streq(m, "read") ? 2u
                   : streq(m, "ap8") ? 3u : 0u;
        } else {
            die("usage: s2_usb_bench --dev PATH [--mode bench|streamraw|read|ap8]\n"
                "                    [--depth N] [--chunk BYTES] [--bytes N]\n"
                "                    [--ant M] [--bw N] [--tap N] [--a3 WORD] [--addr A]\n");
        }
    }
    if (!o.dev) die("--dev /dev/bus/usb/BBB/DDD is required");

    if (o.depth < 1u) o.depth = 1u;
    if (o.depth > MAX_DEPTH) o.depth = MAX_DEPTH;
    if (o.chunk < 4096u) o.chunk = 4096u;
    if (o.chunk > MAX_CHUNK) o.chunk = MAX_CHUNK;
    if (o.total == 0u) o.total = 0x800000u;

    fd = (int)sys_open(o.dev, O_RDWR);
    if (fd < 0) die("open device failed (need root, and the daemon must be stopped)");

    {
        u32 iface = IFACE_BULK10;
        if (sys_ioctl(fd, USBDEVFS_CLAIMINTERFACE, &iface) < 0)
            die("CLAIMINTERFACE(10) failed - is s2_sdr_daemon still running?");
    }

    if (send_hdr(fd, &o, &rsp) != 0) die("command failed (hook not armed?)");

    /* ap8 D-cache window: if this unit refuses the cached ring window (its quiet
     * window is not cacheable here), drop the m7c bit and retry once uncached,
     * exactly like the daemon, so a bench number is never attributed to the wrong
     * data path. */
    if (o.mode == 3u && rsp.status == ODJI_ERR_DCACHE_REFUSED &&
        (o.a3 & ODJI_M7C_FLAG) != 0u) {
        out_str("[ap8] dcache refused, retrying uncached\n");
        o.a3 &= ~ODJI_M7C_FLAG;
        if (send_hdr(fd, &o, &rsp) != 0) die("ap8 retry failed");
    }
    if (rsp.len == 0u) die("AP returned zero-length payload (hook error?)");

    {
        u32 expected = rsp.len ? rsp.len : o.total;
        u32 got = 0, submitted = 0, inflight = 0;
        u64 t0 = now_us();

        /* Prime the pipeline. */
        for (i = 0; i < o.depth && submitted < expected; i++) {
            u32 rem = expected - submitted;
            u32 n = rem < o.chunk ? rem : o.chunk;
            struct usbdevfs_urb *u = &g_urb[i];
            u8 *p = (u8 *)u;
            for (u32 b = 0; b < (u32)sizeof(*u); b++) p[b] = 0;
            u->type = USBDEVFS_URB_TYPE_BULK;
            u->endpoint = EP_IN;
            u->buffer = g_buf[i];
            u->buffer_length = (int)n;
            u->usercontext = (void *)(u64)i;
            if (sys_ioctl(fd, USBDEVFS_SUBMITURB, u) < 0)
                die("SUBMITURB failed");
            submitted += n;
            inflight++;
        }

        while (inflight > 0) {
            struct usbdevfs_urb *r = NULL;
            if (sys_ioctl(fd, USBDEVFS_REAPURB, &r) < 0 || !r)
                die("REAPURB failed");
            inflight--;
            if (r->status < 0) {
                out_str("ERROR: URB status="); out_u64((u64)(s64)r->status);
                out_str("\n");
                break;
            }
            if (r->actual_length > 0) got += (u32)r->actual_length;

            if (submitted < expected) {
                u32 rem = expected - submitted;
                u32 n = rem < o.chunk ? rem : o.chunk;
                r->status = 0;
                r->actual_length = 0;
                r->buffer_length = (int)n;
                if (sys_ioctl(fd, USBDEVFS_SUBMITURB, r) < 0)
                    die("resubmit failed");
                submitted += n;
                inflight++;
            }
        }

        {
            u64 dt = now_us() - t0;
            u64 mbs100 = (u64)got * 100000000ull / (1048576ull * (dt ? dt : 1));
            out_str("mode=");
            out_str(o.mode == 1 ? "streamraw" : o.mode == 2 ? "read"
                  : o.mode == 3 ? "ap8" : "bench");
            out_str(" depth="); out_u64(o.depth);
            out_str(" chunk="); out_u64(o.chunk);
            out_str(" bytes="); out_u64(got);
            out_str(" time_us="); out_u64(dt);
            out_str(" -> "); out_u64(mbs100 / 100u);
            out_str("."); out_u64(mbs100 % 100u);
            out_str(" MB/s\n");
        }
    }

    /* Teardown: discard any URB still outstanding so the host side is clean for
     * the next opener (matches s2_usb3_ctl's async_cancel).  DISCARDURB on an
     * already-completed URB is a harmless no-op.  NOTE: this clears the *host*
     * queue only; if the run broke early the hook can still be blocked device-side
     * in DEV_WRITE (see the KNOWN LIMITATION above), which needs a bringup. */
    for (i = 0; i < o.depth; i++)
        sys_ioctl(fd, USBDEVFS_DISCARDURB, &g_urb[i]);

    {
        u32 iface = IFACE_BULK10;
        sys_ioctl(fd, USBDEVFS_RELEASEINTERFACE, &iface);
    }
    sys_close(fd);
    return 0;
}

/* Linux aarch64 static entry: argc at [sp], argv at sp+8. */
__attribute__((naked)) void _start(void)
{
    __asm__ volatile(
        "ldr x0, [sp]\n"
        "add x1, sp, #8\n"
        "bl c_main\n"
        "mov x8, #94\n"
        "svc #0\n"
    );
}
