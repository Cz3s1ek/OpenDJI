/*
 * s2_usb3_ctl.c — Freestanding static aarch64 Linux usbfs USB 3.0 SuperSpeed client
 * for Sparrow2 s2_ap_hook (DJI Goggles N3, 2ca3:1020 interface 10: ep 0x0b / ep 0x8b).
 *
 * Zero libc dependencies (matches tools/die_usb/build.sh for E3T zv300 kernel).
 *
 * Usage:
 *   s2_usb3_ctl ping
 *   s2_usb3_ctl r32 <hex_addr> [dec_count]
 *   s2_usb3_ctl w32 <hex_addr> <hex_val>
 *   s2_usb3_ctl read <hex_addr> <hex_len> <outfile>
 *   s2_usb3_ctl iq <outfile> [hex_len] [hex_cfg] [hex_mux0] [hex_mux1]
 *   s2_usb3_ctl iqarm [hex_cfg] [hex_len] [hex_mux0] [hex_mux1]
 *   s2_usb3_ctl stream [hex_total] [decim] [ant|mask|word<<8] [shift] [outfile|-]
 *   s2_usb3_ctl streamraw [hex_total] [ant_hex] [bw_dec] [tap_dec] [outfile|-]
 *   s2_usb3_ctl demods8 [hex_total] [ant_mask] [word] [outfile|-]
 *   s2_usb3_ctl ant [nf_hex] [n3|g3]
 *   s2_usb3_ctl antsurvey [nf_hex] [n3|g3]
 *   s2_usb3_ctl restore
 *   s2_usb3_ctl bench [hex_bytes] [hex_addr]
 *   s2_usb3_ctl bench-async [hex_addr] [hex_bytes] [dec_chunk] [dec_depth]
 */

#include "usb_bulk.h"

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long      u64;
typedef signed long        s64;
typedef unsigned long      size_t;

#define NULL ((void *)0)

/* Linux aarch64 syscall numbers */
#define SYS_ioctl         29
#define SYS_openat        56
#define SYS_close         57
#define SYS_getdents64    61
#define SYS_read          63
#define SYS_write         64
#define SYS_exit_group    94
#define SYS_nanosleep     101
#define SYS_clock_gettime 113

#define AT_FDCWD          (-100)
#define O_RDONLY          0
#define O_WRONLY          1
#define O_RDWR            2
#define O_CREAT           0100
#define O_TRUNC           01000
#define O_DIRECTORY       040000
#define CLOCK_MONOTONIC   1

/* Linux usbdevice_fs.h ioctls */
#define USBDEVFS_BULK             0xc0185502UL
#define USBDEVFS_SUBMITURB        0x8038550aUL
#define USBDEVFS_DISCARDURB       0x0000550bUL
#define USBDEVFS_REAPURB          0x4008550cUL
#define USBDEVFS_REAPURBNDELAY    0x4008550dUL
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

struct timespec {
    s64 tv_sec;
    s64 tv_nsec;
};

struct linux_dirent64 {
    u64 d_ino;
    s64 d_off;
    u16 d_reclen;
    u8  d_type;
    char d_name[];
};

#define VID_DJI         0x2ca3u
#define PID_SPARROW2    0x1020u
#define IFACE_BULK10    10u
#define EP_OUT          0x0bu
#define EP_IN           0x8bu

#define ODJI_MAGIC      0x494a444fu
#define CMD_PING        1u
#define CMD_R32         2u
#define CMD_W32         3u
#define CMD_READ_MEM    4u
#define CMD_IQ_CAPTURE  5u
#define CMD_BENCH_TX    6u
#define CMD_IQ_ARM_ONLY 7u
#define CMD_W32_BATCH    8u
#define CMD_TUNE_5G      9u
#define CMD_SET_BW       10u
#define CMD_SCAN_CH      11u
#define CMD_IQ_STREAM_I8     12u
#define CMD_IQ_STREAM_RAW    13u
#define CMD_RESTORE_DIGITAL  14u
#define CMD_IQ_DEMOD_S8      15u
/* 16u = CMD_SET_BW_EX */
#define CMD_SEARCH_HOLD      17u
#define CMD_SET_GAIN         18u
#define CMD_USB_POOL         19u
#define CMD_IQ_CAPTURE_ALIGN 20u
#define CMD_FM_FE_BENCH      64u

struct __attribute__((packed)) odji_req {
    u32 magic, cmd, a0, a1, a2, a3;
};

struct __attribute__((packed)) odji_rsp {
    u32 magic, cmd, status, len;
};

static inline s64 sc6(u64 nr, u64 a0, u64 a1, u64 a2, u64 a3, u64 a4, u64 a5)
{
    register u64 x8 __asm__("x8") = nr;
    register u64 x0 __asm__("x0") = a0;
    register u64 x1 __asm__("x1") = a1;
    register u64 x2 __asm__("x2") = a2;
    register u64 x3 __asm__("x3") = a3;
    register u64 x4 __asm__("x4") = a4;
    register u64 x5 __asm__("x5") = a5;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory");
    return (s64)x0;
}

static s64 sys_open(const char *p, int flags, int mode)
{ return sc6(SYS_openat, (u64)AT_FDCWD, (u64)p, (u64)flags, (u64)mode, 0, 0); }
static s64 sys_close(int fd) { return sc6(SYS_close, (u64)fd, 0, 0, 0, 0, 0); }
static s64 sys_read(int fd, void *b, size_t n) { return sc6(SYS_read, (u64)fd, (u64)b, n, 0, 0, 0); }
static s64 sys_write(int fd, const void *b, size_t n) { return sc6(SYS_write, (u64)fd, (u64)b, n, 0, 0, 0); }
static s64 sys_ioctl(int fd, u64 req, void *arg) { return sc6(SYS_ioctl, (u64)fd, req, (u64)arg, 0, 0, 0); }
static s64 sys_getdents64(int fd, void *b, size_t n) { return sc6(SYS_getdents64, (u64)fd, (u64)b, n, 0, 0, 0); }
__attribute__((unused)) static void sys_exit(int code) { sc6(SYS_exit_group, (u64)code, 0, 0, 0, 0, 0); for(;;); }

static u64 now_us(void)
{
    struct timespec ts = {0, 0};
    sc6(SYS_clock_gettime, CLOCK_MONOTONIC, (u64)&ts, 0, 0, 0, 0);
    return (u64)ts.tv_sec * 1000000ULL + (u64)ts.tv_nsec / 1000ULL;
}

static void sleep_us(u64 us)
{
    struct timespec ts;
    ts.tv_sec  = (s64)(us / 1000000ULL);
    ts.tv_nsec = (s64)((us % 1000000ULL) * 1000ULL);
    sc6(SYS_nanosleep, (u64)&ts, 0, 0, 0, 0, 0);
}

#define EINTR_  4
#define EAGAIN_ 11

static size_t slen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
static int streq(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return (*a == 0 && *b == 0);
}
static int has_char(const char *s, char c) { while (*s) { if (*s++ == c) return 1; } return 0; }
static void scpy(char *d, const char *s) { while ((*d++ = *s++) != 0); }
static void scat(char *d, const char *s) { while (*d) d++; scpy(d, s); }

static void out_str(const char *s) { sys_write(1, s, slen(s)); }
static void err_str(const char *s) { sys_write(2, s, slen(s)); }

static void out_u64(u64 v)
{
    char b[24]; int i = 0;
    if (v == 0) { sys_write(1, "0", 1); return; }
    while (v) { b[i++] = (char)('0' + (v % 10)); v /= 10; }
    while (i--) sys_write(1, &b[i], 1);
}

static void out_s64(s64 v)
{
    if (v < 0) { sys_write(1, "-", 1); v = -v; }
    out_u64((u64)v);
}

static void out_hex32(u32 v)
{
    static const char H[] = "0123456789abcdef";
    char b[8];
    for (int i = 7; i >= 0; i--) { b[i] = H[v & 0xf]; v >>= 4; }
    sys_write(1, b, 8);
}

static u32 parse_hex(const char *s)
{
    u32 v = 0;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    while (*s) {
        char c = *s++;
        u32 d;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (u32)(c - 'A' + 10);
        else break;
        v = (v << 4) | d;
    }
    return v;
}

static u32 parse_dec(const char *s)
{
    u32 v = 0;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) return parse_hex(s);
    while (*s >= '0' && *s <= '9') v = v * 10u + (u32)(*s++ - '0');
    return v;
}

static u32 isqrt32_cli(u32 x)
{
    u32 r = 0u, bit = 1u << 30;
    while (bit > x) bit >>= 2;
    while (bit != 0u) {
        if (x >= r + bit) { x -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
        bit >>= 2;
    }
    return r;
}

/* RMS x10 of one lane in a 2x2 int16 capture (8 bytes per sample pair). */
static u32 chain_rms_x10_cli(const u8 *raw, u32 nbytes, u32 word)
{
    u32 npairs = nbytes / 8u;
    if (npairs < 256u) return 0u;
    u32 n = npairs / 4u;
    u32 start = npairs - n;
    if (n == 0u) return 0u;
    if (n > 8192u) n = 8192u;
    const short *s = (const short *)raw;
    s64 si = 0, sq = 0;
    for (u32 k = start; k < start + n; k++) {
        si += s[4u * k + word * 2u + 0u];
        sq += s[4u * k + word * 2u + 1u];
    }
    s64 mi = si / (s64)n, mq = sq / (s64)n;
    u64 e = 0;
    for (u32 k = start; k < start + n; k++) {
        s64 di = (s64)s[4u * k + word * 2u + 0u] - mi;
        s64 dq = (s64)s[4u * k + word * 2u + 1u] - mq;
        e += (u64)(di * di + dq * dq);
    }
    return isqrt32_cli((u32)((e * 100ULL) / n));
}

/* DC-removed per-lane powers and cross-lane dot product for a 2x2 capture. */
static int pair_stats_cli(const u8 *raw, u32 nbytes,
                          u64 *out_p0, u64 *out_p1, s64 *out_dot, int *out_sign)
{
    u32 npairs = nbytes / 8u;
    if (npairs < 256u) return -1;
    u32 n = npairs / 4u;
    u32 start = npairs - n;
    if (n == 0u) return -1;
    if (n > 65536u) n = 65536u;
    const short *s = (const short *)raw;
    s64 s0i = 0, s0q = 0, s1i = 0, s1q = 0;
    for (u32 k = start; k < start + n; k++) {
        s0i += s[4u * k + 0u]; s0q += s[4u * k + 1u];
        s1i += s[4u * k + 2u]; s1q += s[4u * k + 3u];
    }
    s64 m0i = s0i / (s64)n, m0q = s0q / (s64)n;
    s64 m1i = s1i / (s64)n, m1q = s1q / (s64)n;
    u64 e0 = 0, e1 = 0;
    s64 dot = 0;
    for (u32 k = start; k < start + n; k++) {
        s64 di0 = (s64)s[4u * k + 0u] - m0i;
        s64 dq0 = (s64)s[4u * k + 1u] - m0q;
        s64 di1 = (s64)s[4u * k + 2u] - m1i;
        s64 dq1 = (s64)s[4u * k + 3u] - m1q;
        e0 += (u64)(di0 * di0 + dq0 * dq0);
        e1 += (u64)(di1 * di1 + dq1 * dq1);
        dot += di0 * di1 + dq0 * dq1;
    }
    *out_p0 = e0; *out_p1 = e1; *out_dot = dot;
    *out_sign = dot < 0 ? -1 : 1;
    return 0;
}

static int read_sys_str(const char *path, char *buf, size_t max)
{
    s64 fd = sys_open(path, O_RDONLY, 0);
    if (fd < 0) return -1;
    s64 n = sys_read((int)fd, buf, max - 1);
    sys_close((int)fd);
    if (n <= 0) return -1;
    buf[n] = 0;
    return 0;
}

static void fmt_3dec(char *dst, u32 v)
{
    dst[0] = (char)('0' + (v / 100u) % 10u);
    dst[1] = (char)('0' + (v / 10u) % 10u);
    dst[2] = (char)('0' + v % 10u);
    dst[3] = 0;
}

static int open_sparrow2_bulk10(void)
{
    s64 dfd = sys_open("/sys/bus/usb/devices", O_RDONLY | O_DIRECTORY, 0);
    if (dfd < 0) { err_str("ERROR: open /sys/bus/usb/devices\n"); return -1; }

    static u8 dbuf[8192];
    char devpath[64]; devpath[0] = 0;

    for (;;) {
        s64 n = sys_getdents64((int)dfd, dbuf, sizeof(dbuf));
        if (n <= 0) break;
        s64 pos = 0;
        while (pos < n) {
            struct linux_dirent64 *de = (struct linux_dirent64 *)(dbuf + pos);
            pos += de->d_reclen;
            const char *name = de->d_name;
            if (name[0] == '.' || has_char(name, ':')) continue;
            char p[160], tmp[32];

            scpy(p, "/sys/bus/usb/devices/"); scat(p, name); scat(p, "/idVendor");
            if (read_sys_str(p, tmp, sizeof(tmp)) != 0 || parse_hex(tmp) != VID_DJI) continue;

            scpy(p, "/sys/bus/usb/devices/"); scat(p, name); scat(p, "/idProduct");
            if (read_sys_str(p, tmp, sizeof(tmp)) != 0 || parse_hex(tmp) != PID_SPARROW2) continue;

            scpy(p, "/sys/bus/usb/devices/"); scat(p, name); scat(p, "/busnum");
            if (read_sys_str(p, tmp, sizeof(tmp)) != 0) continue;
            u32 bus = parse_dec(tmp);

            scpy(p, "/sys/bus/usb/devices/"); scat(p, name); scat(p, "/devnum");
            if (read_sys_str(p, tmp, sizeof(tmp)) != 0) continue;
            u32 dev = parse_dec(tmp);

            char b3[4], d3[4];
            fmt_3dec(b3, bus); fmt_3dec(d3, dev);
            scpy(devpath, "/dev/bus/usb/"); scat(devpath, b3); scat(devpath, "/"); scat(devpath, d3);
            break;
        }
        if (devpath[0]) break;
    }
    sys_close((int)dfd);

    if (!devpath[0]) { err_str("ERROR: 2ca3:1020 not found\n"); return -1; }
    s64 fd = sys_open(devpath, O_RDWR, 0);
    if (fd < 0) { err_str("ERROR: open usbfs failed\n"); return -1; }
    u32 iface = IFACE_BULK10;
    if (sys_ioctl((int)fd, USBDEVFS_CLAIMINTERFACE, &iface) < 0) {
        err_str("ERROR: CLAIMINTERFACE(10) failed\n");
        sys_close((int)fd);
        return -1;
    }
    return (int)fd;
}

static s64 bulk_xfer(int fd, u32 ep, void *buf, u32 len, u32 timeout_ms)
{
    struct usbdevfs_bulktransfer bt;
    bt.ep = ep; bt.len = len; bt.timeout = timeout_ms; bt._pad = 0; bt.data = buf;
    return sys_ioctl(fd, USBDEVFS_BULK, &bt);
}

static int bulk_read_exact(int fd, u8 *dst, u32 total, u32 timeout_ms)
{
    u32 got = 0;
    while (got < total) {
        u32 rem = total - got;
        u32 chunk = rem > 65536u ? 65536u : rem;
        s64 n = bulk_xfer(fd, EP_IN, dst + got, chunk, timeout_ms);
        if (n < 0) {
            err_str("ERROR: bulk IN rc="); out_s64(n); err_str("\n");
            return -1;
        }
        if (n == 0) continue;
        got += (u32)n;
    }
    return 0;
}

static int send_cmd_hdr(int fd, u32 cmd, u32 a0, u32 a1, u32 a2, u32 a3,
                        struct odji_rsp *rsp, u32 timeout_ms)
{
    struct odji_req req = { ODJI_MAGIC, cmd, a0, a1, a2, a3 };
    s64 n = bulk_xfer(fd, EP_OUT, &req, sizeof(req), 2000);
    if (n != (s64)sizeof(req)) {
        err_str("ERROR: bulk OUT rc="); out_s64(n); err_str("\n");
        return -1;
    }
    if (bulk_read_exact(fd, (u8 *)rsp, sizeof(*rsp), timeout_ms) != 0) return -1;
    if (rsp->magic != ODJI_MAGIC || rsp->cmd != cmd) {
        err_str("ERROR: bad rsp magic="); out_hex32(rsp->magic); err_str("\n");
        return -1;
    }
    return 0;
}

static int write_file_all(const char *path, const u8 *buf, u32 len)
{
    s64 fd = sys_open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { err_str("ERROR: create outfile\n"); return -1; }
    u32 off = 0;
    while (off < len) {
        s64 n = sys_write((int)fd, buf + off, len - off);
        if (n <= 0) { sys_close((int)fd); return -1; }
        off += (u32)n;
    }
    sys_close((int)fd);
    return 0;
}

/* Static 2 MiB BSS transfer buffer (safe with -Wl,-z,max-page-size=4096) */
static u8 g_xfer_buf[2u * 1024u * 1024u];

/*
 * Depth-N bulk-IN path.
 *
 * 128 URBs of 8-32 KiB is the shape the third-party stack measures at
 * 94 MB/s on this same endpoint; our default is deliberately smaller (8 KiB,
 * depth 8) because it is the documented bench default, not a device limit.
 * The pool has one extra buffer so the driver can re-post a freed buffer
 * before the consumer touches the completion that freed it.
 */
#define ASYNC_MAX_DEPTH 128u
#define ASYNC_MAX_BUFS  (ASYNC_MAX_DEPTH + 1u)
#define ASYNC_MAX_CHUNK 65536u
#define ASYNC_SYNC_CHUNK 65536u
#define ASYNC_IDLE_TIMEOUT_US 5000000ULL

static u8 g_async_pool[ASYNC_MAX_BUFS][ASYNC_MAX_CHUNK] __attribute__((aligned(4096)));
static struct usb_bulk_buf g_async_bufs[ASYNC_MAX_BUFS];
static struct usbdevfs_urb g_async_urbs[ASYNC_MAX_BUFS];

struct async_ctx {
    int fd;
    u64 deadline_us;
    u32 nbuf;
    s64 out_fd;                 /* -1: discard (throughput only) */
    u32 inflight[(ASYNC_MAX_BUFS + 31u) / 32u];
};

static void async_mask_set(struct async_ctx *c, u32 i)
{ c->inflight[i >> 5] |= 1u << (i & 31u); }

static void async_mask_clr(struct async_ctx *c, u32 i)
{ c->inflight[i >> 5] &= ~(1u << (i & 31u)); }

static int async_mask_test(struct async_ctx *c, u32 i)
{ return (c->inflight[i >> 5] & (1u << (i & 31u))) != 0u; }

static int async_mask_any(struct async_ctx *c)
{
    u32 i;
    for (i = 0; i < (u32)(sizeof(c->inflight) / sizeof(c->inflight[0])); i++)
        if (c->inflight[i]) return 1;
    return 0;
}

static int async_submit(void *ctx, struct usb_bulk_buf *b)
{
    struct async_ctx *c = (struct async_ctx *)ctx;
    struct usbdevfs_urb *u = &g_async_urbs[b->cookie];
    u8 *p = (u8 *)u;
    u32 i;

    for (i = 0; i < (u32)sizeof(*u); i++) p[i] = 0;
    u->type          = USBDEVFS_URB_TYPE_BULK;
    u->endpoint      = EP_IN;
    u->buffer        = b->data;
    u->buffer_length = (int)b->len;
    u->usercontext   = (void *)(u64)b->cookie;

    if (sys_ioctl(c->fd, USBDEVFS_SUBMITURB, u) < 0) return -1;
    async_mask_set(c, b->cookie);
    return 0;
}

static int async_reap(void *ctx, struct usb_bulk_buf *out)
{
    struct async_ctx *c = (struct async_ctx *)ctx;

    for (;;) {
        struct usbdevfs_urb *r = NULL;
        s64 rc = sys_ioctl(c->fd, USBDEVFS_REAPURBNDELAY, &r);
        if (rc == 0 && r) {
            u32 cookie = (u32)(u64)r->usercontext;
            out->cookie = cookie;
            out->status = r->status;
            out->actual = (u32)r->actual_length;
            async_mask_clr(c, cookie);
            c->deadline_us = now_us() + ASYNC_IDLE_TIMEOUT_US;
            return 0;
        }
        /* EAGAIN/EINTR mean "nothing yet"; anything else is a real error. */
        if (rc < 0 && rc != -EAGAIN_ && rc != -EINTR_) return -1;
        if (now_us() >= c->deadline_us) return -1;
        sleep_us(50);
    }
}

static void async_cancel(void *ctx)
{
    struct async_ctx *c = (struct async_ctx *)ctx;
    u32 i;

    for (i = 0; i < c->nbuf; i++) {
        if (!async_mask_test(c, i)) continue;
        sys_ioctl(c->fd, USBDEVFS_DISCARDURB, &g_async_urbs[i]);
    }

    c->deadline_us = now_us() + ASYNC_IDLE_TIMEOUT_US;
    while (async_mask_any(c)) {
        struct usbdevfs_urb *r = NULL;
        s64 rc = sys_ioctl(c->fd, USBDEVFS_REAPURBNDELAY, &r);
        if (rc == 0 && r) {
            async_mask_clr(c, (u32)(u64)r->usercontext);
            continue;
        }
        if (rc < 0 && rc != -EAGAIN_ && rc != -EINTR_) break;
        if (now_us() >= c->deadline_us) break;
        sleep_us(50);
    }
    for (i = 0; i < (u32)(sizeof(c->inflight) / sizeof(c->inflight[0])); i++)
        c->inflight[i] = 0u;
}

static int async_write(void *ctx, const ub_u8 *data, ub_u32 len)
{
    struct async_ctx *c = (struct async_ctx *)ctx;
    u32 off = 0;

    if (c->out_fd < 0) return 0;
    while (off < len) {
        s64 n = sys_write((int)c->out_fd, data + off, len - off);
        if (n <= 0) return -1;
        off += (u32)n;
    }
    return 0;
}

static int async_sync_read(void *ctx, ub_u8 *dst, ub_u32 len, ub_u32 *got)
{
    struct async_ctx *c = (struct async_ctx *)ctx;
    s64 n = bulk_xfer(c->fd, EP_IN, dst, len, 5000);
    if (n < 0) return -1;
    *got = (u32)n;
    return 0;
}

/*
 * Run the ordered pipeline over `total` bytes.  Returns 0 on success, <0 on
 * error.  *mode: 0 = pure async, 1 = async then synchronous fallback, 2 = the
 * kernel refused the first URB so everything came from the fallback.
 */
static int run_async_stream(int fd, u32 total, u32 chunk, u32 depth, s64 out_fd,
                            u32 *got, u32 *high_water, u32 *mode,
                            u32 *fallback_bytes)
{
    struct usb_bulk p;
    struct usb_bulk_ops ops;
    struct async_ctx ac;
    u32 nbuf, i;
    int rc;

    if (total == 0u) return -1;
    if (chunk == 0u) chunk = 8192u;
    if (chunk > ASYNC_MAX_CHUNK) chunk = ASYNC_MAX_CHUNK;
    if (depth == 0u) depth = 8u;
    if (depth > ASYNC_MAX_DEPTH) depth = ASYNC_MAX_DEPTH;
    nbuf = depth + 1u;
    if (nbuf > ASYNC_MAX_BUFS) nbuf = ASYNC_MAX_BUFS;

    for (i = 0; i < nbuf; i++) {
        g_async_bufs[i].data = g_async_pool[i];
        g_async_bufs[i].cap  = chunk;
    }
    if (usb_bulk_init(&p, g_async_bufs, nbuf, depth, chunk, total) != 0)
        return -1;

    for (i = 0; i < (u32)(sizeof(ac.inflight) / sizeof(ac.inflight[0])); i++)
        ac.inflight[i] = 0u;
    ac.fd          = fd;
    ac.nbuf        = nbuf;
    ac.out_fd      = out_fd;
    ac.deadline_us = now_us() + ASYNC_IDLE_TIMEOUT_US;

    for (i = 0; i < (u32)sizeof(ops); i++) ((u8 *)&ops)[i] = 0;
    ops.submit    = async_submit;
    ops.reap      = async_reap;
    ops.cancel    = async_cancel;
    ops.write     = async_write;
    ops.sync_read = async_sync_read;
    ops.sync_buf  = g_xfer_buf;
    ops.sync_cap  = ASYNC_SYNC_CHUNK;

    rc = usb_bulk_stream(&p, &ops, &ac);

    *got            = p.consumed;
    *high_water     = p.high_water;
    *fallback_bytes = p.fallback_bytes;
    *mode = p.fallback_used ? (p.fallback_bytes >= total ? 2u : 1u) : 0u;
    return rc;
}

static void print_rate(u64 bytes, u64 dt_us)
{
    if (dt_us == 0) dt_us = 1;
    u64 ms_10 = (dt_us + 50ULL) / 100ULL;
    /* MB/s * 100 = bytes * 100 / (1048576 * dt_us / 1e6) = bytes * 1e8 / (1048576 * dt_us) */
    u64 mbs_100 = (bytes * 100000000ULL) / (1048576ULL * dt_us);
    out_u64(ms_10 / 10ULL); out_str("."); out_u64(ms_10 % 10ULL); out_str(" ms (");
    out_u64(mbs_100 / 100ULL); out_str(".");
    u64 frac = mbs_100 % 100ULL;
    if (frac < 10) out_str("0");
    out_u64(frac);
    out_str(" MB/s)");
}

int c_main(int argc, char **argv)
{
    if (argc < 2) {
        err_str("Usage: s2_usb3_ctl <ping|r32|w32|read|iq|iqarm|tune|bw|scan|stream|streamraw|demods8|ant|antsurvey|hold|gain|restore|pool|bench|bench-async|febench> ...\n"
                "  align <out> <bytes_hex> <offset_samples> [ant_hex] [lane]  bw4 snapshot\n"
                "  ant [nf_hex] [n3|g3]                 probe RXDFE chains (RMS)\n"
                "  antsurvey [nf_hex] [n3|g3]           every chain + every pair, with correlation\n"
                "  bench-async [addr_hex] [bytes_hex] [chunk_dec] [depth_dec]\n"
                "                                       depth-N URB read; defaults 0x731d8000 0x800000 8192 8\n"
                "  demods8 [total_hex] [ant_mask] [word] [out|-] [--dcache]  AP FM-S8 phase stream\n"
                "  hold [on|off|status]                 G3 za530_pro O4 search-hold toggle/query\n"
                "  gain <db_dec|stock> [slowdc|stockdc] G3 za530_pro manual RX gain + slow DC\n"
                "  streamraw ... [out|-] [async [chunk] [depth]]  depth-N ordered URB path\n"
                "  pool [report|widen [size]|revert]   bulk-class DMA element size (2 KiB stock)\n"
                "                                       widen: 512-aligned, 4096..ODJI_USB_POOL_NODE\n");
        return 2;
    }

    int fd = open_sparrow2_bulk10();
    if (fd < 0) return 1;

    int rc = 0;
    const char *op = argv[1];

    if (streq(op, "ping")) {
        struct odji_rsp rsp;
        u32 info[8];
        if (send_cmd_hdr(fd, CMD_PING, 0, 0, 0, 0, &rsp, 3000) != 0 ||
            rsp.len > sizeof(info) ||
            bulk_read_exact(fd, (u8 *)info, rsp.len, 3000) != 0) { rc = 1; goto out; }
        out_str("PONG tick="); out_u64(info[0]);
        out_str(" dump_id=0x"); out_hex32(info[1]);
        out_str(" dump_cfg=0x"); out_hex32(info[2]);
        out_str(" dump_dst=0x"); out_hex32(info[3]);
        out_str(" rxdfetop=0x"); out_hex32(info[4]);
        out_str(" rfc_id=0x"); out_hex32(info[5]);
        out_str(" txpool="); out_u64(info[6]); out_str("x"); out_u64(info[7]);
        out_str("\n");
    } else if (streq(op, "pool")) {
        /* pool [report|widen [hex_size]|revert]
         *
         * report  - read-only dump of the stock bulk-class pool: the class
         *           address, the two (size,count) configs, and the five
         *           device->host elements {address, buf, cap}.  With the
         *           stock 0x800 element every DEV_WRITE is split into 2 KiB
         *           submissions, which is the ~31 MB/s ceiling.
         * widen   - replace the five element buffers with 5 x size bytes of
         *           hook RAM and raise cap (needs an ODJI_USB_POOL_WIDEN=1
         *           hook image).  size is 512-aligned, 4 KiB..the hook's
         *           ODJI_USB_POOL_NODE (16384 default).  The rate then follows
         *           the *host* chunk: ~67 MB/s predicted at 8 KiB, ~83 at
         *           16 KiB (third-party fit, not measured here).
         * revert  - restore the stock buffers and caps. */
        u32 mode = 0u, size = 0u;
        if (argc >= 3) {
            if (streq(argv[2], "widen")) {
                mode = 1u;
                size = (argc >= 4) ? parse_dec(argv[3]) : 16384u;
            } else if (streq(argv[2], "revert")) {
                mode = 2u;
            }
        }
        struct odji_rsp rsp;
        u32 info[32];
        if (send_cmd_hdr(fd, CMD_USB_POOL, mode, size, 0x0d1b0001u, 0, &rsp, 3000) != 0 ||
            rsp.len > sizeof(info) ||
            bulk_read_exact(fd, (u8 *)info, rsp.len, 3000) != 0) { rc = 1; goto out; }
        out_str("status="); out_u64(rsp.status);
        if (rsp.status == 1u)
            out_str(" (report only: rebuild the hook with -DODJI_USB_POOL_WIDEN=1)");
        else if (rsp.status == 6u)
            out_str(" (size must be 512-aligned, 4 KiB..ODJI_USB_POOL_NODE;"
                    " rebuild with -DODJI_USB_POOL_NODE=<n> for a larger slot)");
        else if (rsp.status == 8u)
            out_str(" (endpoint busy: stop the stream, all five elements must be parked)");
        else if (rsp.status == 9u)
            out_str(" (class was torn down since the widen; record dropped, nothing written)");
        out_str(" opened=0x"); out_hex32(info[0]);
        out_str(" delta=0x"); out_hex32(info[1]);
        out_str(" class=0x"); out_hex32(info[2]);
        out_str("\n  cfg0="); out_u64(info[3]); out_str("/"); out_u64(info[4]);
        out_str(" cfg1="); out_u64(info[5]); out_str("/"); out_u64(info[6]);
        out_str(" ring_mask=0x"); out_hex32(info[7]);
        out_str(" node_size="); out_u64(info[14]);
        out_str(" can_widen="); out_u64(info[15]);
        out_str(" widened="); out_u64(info[16]);
        if (info[16] == 2u) out_str("(stale record dropped)");
        out_str("\n  wp pool=0x"); out_hex32(info[8]);
        out_str(" mp=0x"); out_hex32(info[9]);
        out_str(" count="); out_u64(info[10]);
        out_str(" array=0x"); out_hex32(info[11]);
        out_str("  rp pool=0x"); out_hex32(info[12]);
        out_str(" count="); out_u64(info[13]);
        out_str("\n");
        for (u32 i = 0; i < 5u; i++) {
            out_str("  elem["); out_u64(i); out_str("]=0x"); out_hex32(info[17 + i]);
            out_str(" buf=0x"); out_hex32(info[22 + i]);
            out_str(" cap="); out_u64(info[27 + i]);
            out_str("\n");
        }
    } else if (streq(op, "r32") && argc >= 3) {
        u32 addr = parse_hex(argv[2]);
        u32 cnt  = (argc >= 4) ? parse_dec(argv[3]) : 1u;
        if (cnt > 512u) cnt = 512u;
        struct odji_rsp rsp;
        u32 buf[512];
        if (send_cmd_hdr(fd, CMD_R32, addr, cnt, 0, 0, &rsp, 3000) != 0 ||
            bulk_read_exact(fd, (u8 *)buf, rsp.len, 3000) != 0) { rc = 1; goto out; }
        for (u32 i = 0; i < rsp.len / 4u; i += 4u) {
            out_str("0x"); out_hex32(addr + i * 4u); out_str(":");
            for (u32 j = 0; j < 4u && (i + j) < rsp.len / 4u; j++) {
                out_str(" "); out_hex32(buf[i + j]);
            }
            out_str("\n");
        }
    } else if (streq(op, "w32") && argc >= 4) {
        u32 addr = parse_hex(argv[2]);
        u32 val  = parse_hex(argv[3]);
        struct odji_rsp rsp;
        u32 rb = 0;
        if (send_cmd_hdr(fd, CMD_W32, addr, val, 0, 0, &rsp, 3000) != 0 ||
            bulk_read_exact(fd, (u8 *)&rb, 4, 3000) != 0) { rc = 1; goto out; }
        out_str("W32 0x"); out_hex32(addr); out_str(" = 0x"); out_hex32(val);
        out_str(" -> rb=0x"); out_hex32(rb); out_str("\n");
    } else if (streq(op, "read") && argc >= 5) {
        u32 addr = parse_hex(argv[2]);
        u32 len  = parse_hex(argv[3]);
        if (len > sizeof(g_xfer_buf)) len = sizeof(g_xfer_buf);
        u64 t0 = now_us();
        struct odji_rsp rsp;
        if (send_cmd_hdr(fd, CMD_READ_MEM, addr, len, 0, 0, &rsp, 5000) != 0 ||
            bulk_read_exact(fd, g_xfer_buf, rsp.len, 10000) != 0) { rc = 1; goto out; }
        u64 dt = now_us() - t0;
        if (write_file_all(argv[4], g_xfer_buf, rsp.len) != 0) { rc = 1; goto out; }
        out_str("READ 0x"); out_hex32(addr); out_str(" len="); out_u64(rsp.len);
        out_str(" -> "); out_str(argv[4]); out_str(" in "); print_rate(rsp.len, dt); out_str("\n");
    } else if (streq(op, "iq") && argc >= 3) {
        u32 len  = (argc >= 4) ? parse_hex(argv[3]) : 0x0012c000u;
        u32 cfg  = (argc >= 5) ? parse_hex(argv[4]) : 0x00103100u;
        u32 ant  = (argc >= 6) ? parse_hex(argv[5]) : 0x0000000cu;
        u32 sfc  = (argc >= 7) ? parse_hex(argv[6]) : 0x0000ffffu;
        if (len > sizeof(g_xfer_buf)) len = sizeof(g_xfer_buf);
        u64 t0 = now_us();
        struct odji_rsp rsp;
        if (send_cmd_hdr(fd, CMD_IQ_CAPTURE, cfg, len, ant, sfc, &rsp, 5000) != 0 ||
            bulk_read_exact(fd, g_xfer_buf, rsp.len, 10000) != 0) { rc = 1; goto out; }
        u64 dt = now_us() - t0;
        if (write_file_all(argv[2], g_xfer_buf, rsp.len) != 0) { rc = 1; goto out; }
        out_str("IQ_CAPTURE st=0x"); out_hex32(rsp.status);
        out_str(" cfg=0x"); out_hex32(cfg);
        out_str(" len="); out_u64(rsp.len);
        out_str(" -> "); out_str(argv[2]); out_str(" in "); print_rate(rsp.len, dt); out_str("\n");
        out_str("First 8 words:");
        u32 *w = (u32 *)g_xfer_buf;
        for (u32 i = 0; i < 8 && (i * 4u + 4u) <= rsp.len; i++) {
            out_str(" "); out_hex32(w[i]);
        }
        out_str("\n");
    } else if (streq(op, "align") && argc >= 5 && argc <= 7) {
        u32 win = parse_hex(argv[3]);
        u32 off = argv[4][0] == '-' ? 0u - parse_dec(argv[4]+1) : parse_dec(argv[4]);
        u32 ant = argc >= 6 ? parse_hex(argv[5]) : 4u;
        u32 lane = argc >= 7 ? parse_dec(argv[6]) : 0u;
        struct odji_rsp rsp;
        if (!win || win > 0x1e0000u || (win & 7u) ||
            send_cmd_hdr(fd, CMD_IQ_CAPTURE_ALIGN, win, ant, off, lane, &rsp, 8000)) {
            rc = 1; goto out;
        }
        out_str("ALIGN status="); out_u64(rsp.status); out_str("\n");
        if (rsp.status || rsp.len != win ||
            bulk_read_exact(fd, g_xfer_buf, win, 10000) ||
            write_file_all(argv[2], g_xfer_buf, win)) rc = 1;
    } else if (streq(op, "iqarm")) {
        u32 cfg  = (argc >= 3) ? parse_hex(argv[2]) : 0x00130101u;
        u32 len  = (argc >= 4) ? parse_hex(argv[3]) : 0x00010000u;
        u32 mux0 = (argc >= 5) ? parse_hex(argv[4]) : 0x00000cffu;
        u32 mux1 = (argc >= 6) ? parse_hex(argv[5]) : 0x03f30c00u;
        struct odji_rsp rsp;
        u32 res[8];
        if (send_cmd_hdr(fd, CMD_IQ_ARM_ONLY, cfg, len, mux0, mux1, &rsp, 5000) != 0 ||
            bulk_read_exact(fd, (u8 *)res, rsp.len, 3000) != 0) { rc = 1; goto out; }
        out_str("IQ_ARM st=0x"); out_hex32(res[0]);
        out_str(" len=0x"); out_hex32(res[1]);
        out_str(" st2=0x"); out_hex32(res[2]);
        out_str(" cfg=0x"); out_hex32(res[3]);
        out_str(" w0..3="); out_hex32(res[4]); out_str(" "); out_hex32(res[5]);
        out_str(" "); out_hex32(res[6]); out_str(" "); out_hex32(res[7]); out_str("\n");
    } else if (streq(op, "tune") && argc >= 3) {
        u32 nf = parse_hex(argv[2]);
        struct odji_rsp rsp;
        u32 res[2] = {0, 0};
        if (send_cmd_hdr(fd, CMD_TUNE_5G, nf, 0, 0, 0, &rsp, 3000) != 0 ||
            rsp.len > sizeof(res) ||
            bulk_read_exact(fd, (u8 *)res, rsp.len, 3000) != 0) { rc = 1; goto out; }
        out_str("TUNE nf=0x"); out_hex32(nf);
        out_str(" status=0x"); out_hex32(rsp.status);
        out_str(" cur_nf=0x"); out_hex32(res[0]);
        out_str(" lock_ms="); out_u64(res[1]); out_str("\n");
        if (rsp.status != 0) rc = 1;
    } else if (streq(op, "bw") && argc >= 3) {
        u32 bw = parse_dec(argv[2]);
        struct odji_rsp rsp;
        u32 rb = 0;
        if (send_cmd_hdr(fd, CMD_SET_BW, bw, 0, 0, 0, &rsp, 3000) != 0 ||
            bulk_read_exact(fd, (u8 *)&rb, 4, 3000) != 0) { rc = 1; goto out; }
        out_str("BW code="); out_u64(bw);
        out_str(" status=0x"); out_hex32(rsp.status);
        out_str(" reg=0x"); out_hex32(rb); out_str("\n");
        if (rsp.status != 0) rc = 1;
    } else if (streq(op, "scan") && argc >= 3) {
        u32 nf = parse_hex(argv[2]);
        u32 cap_len = (argc >= 4) ? parse_hex(argv[3]) : 0x0003c000u;
        struct odji_rsp rsp;
        u32 res[8] = {0};
        u64 t0 = now_us();
        if (send_cmd_hdr(fd, CMD_SCAN_CH, nf, cap_len, 0, 0, &rsp, 4000) != 0 ||
            rsp.len > sizeof(res) ||
            bulk_read_exact(fd, (u8 *)res, rsp.len, 3000) != 0) { rc = 1; goto out; }
        u64 dt = now_us() - t0;
        out_str("SCAN nf=0x"); out_hex32(res[0]);
        out_str(" lock_ms="); out_u64(res[1]);
        out_str(" nsamp="); out_u64(res[2]);
        out_str(" rms2="); out_u64(res[4] / 100u); out_str(".");
        if ((res[4] % 100u) < 10u) out_str("0");
        out_u64(res[4] % 100u);
        out_str(" pk2="); out_u64(res[5]);
        out_str(" rms3="); out_u64(res[6] / 100u); out_str(".");
        if ((res[6] % 100u) < 10u) out_str("0");
        out_u64(res[6] % 100u);
        out_str(" pk3="); out_u64(res[7]);
        out_str(" dt_ms="); out_u64(dt / 1000u); out_str("\n");
        if (rsp.status != 0) rc = 1;
    } else if (streq(op, "stream")) {
        /* stream [total_hex] [decim] [ant_0or1] [shift] [outfile_or_dash] */
        u32 total = (argc >= 3) ? parse_hex(argv[2]) : 0x00400000u;
        u32 decim = (argc >= 4) ? parse_dec(argv[3]) : 2u;
        u32 ant   = (argc >= 5) ? parse_dec(argv[4]) : 0u;
        u32 shift = (argc >= 6) ? parse_dec(argv[5]) : 0u;
        const char *outpath = (argc >= 7) ? argv[6] : NULL;
        s64 ofd = -1;
        if (outpath && !(outpath[0] == '-' && outpath[1] == 0)) {
            ofd = sys_open(outpath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (ofd < 0) { err_str("ERROR: create stream outfile\n"); rc = 1; goto out; }
        }
        u64 t0 = now_us();
        struct odji_rsp rsp;
        if (send_cmd_hdr(fd, CMD_IQ_STREAM_I8, ant, decim, total, shift, &rsp, 5000) != 0) {
            if (ofd >= 0) sys_close((int)ofd);
            rc = 1; goto out;
        }
        u32 got = 0;
        while (got < rsp.len) {
            u32 rem = rsp.len - got;
            u32 chunk = rem > 32768u ? 32768u : rem;
            s64 n = bulk_xfer(fd, EP_IN, g_xfer_buf, chunk, 5000);
            if (n < 0) { err_str("ERROR: stream bulk IN rc="); out_s64(n); err_str("\n"); rc = 1; break; }
            if (n == 0) continue;
            if (ofd >= 0) sys_write((int)ofd, g_xfer_buf, (size_t)n);
            got += (u32)n;
        }
        if (ofd >= 0) sys_close((int)ofd);
        u64 dt = now_us() - t0;
        out_str("STREAM_I8 ant="); out_u64(ant);
        out_str(" decim="); out_u64(decim);
        out_str(" bytes="); out_u64(got);
        out_str(" in "); print_rate(got, dt); out_str("\n");
    } else if (streq(op, "streamraw")) {
        /* streamraw [total_hex] [ant_hex] [bw_dec] [tap_dec] [outfile_or_dash]
         *           [async [chunk_dec] [depth_dec]]
         *
         * The default is the old synchronous bulk_read_exact loop.  `async`
         * opts into the ordered depth-N path; chunk/depth default to 8192/8. */
        u32 total = (argc >= 3) ? parse_hex(argv[2]) : 0x00800000u;
        u32 ant   = (argc >= 4) ? parse_hex(argv[3]) : 0x04u;
        u32 bw    = (argc >= 5) ? parse_dec(argv[4]) : 0u;
        u32 tap   = (argc >= 6) ? parse_dec(argv[5]) : 1u;
        const char *outpath = (argc >= 7) ? argv[6] : NULL;
        int want_async = (argc >= 8 && streq(argv[7], "async")) ? 1 : 0;
        u32 achunk = (argc >= 9) ? parse_dec(argv[8]) : 8192u;
        u32 adepth = (argc >= 10) ? parse_dec(argv[9]) : 8u;
        s64 ofd = -1;
        if (outpath && !(outpath[0] == '-' && outpath[1] == 0)) {
            ofd = sys_open(outpath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (ofd < 0) { err_str("ERROR: create streamraw outfile\n"); rc = 1; goto out; }
        }
        u64 t0 = now_us();
        struct odji_rsp rsp;
        if (send_cmd_hdr(fd, CMD_IQ_STREAM_RAW, total, ant, bw, tap, &rsp, 5000) != 0) {
            if (ofd >= 0) sys_close((int)ofd);
            rc = 1; goto out;
        }
        u32 expected = rsp.len;
#if ODJI_RAW_STATS_TAIL
        /* Paired streamraw bench build only. Includes the 16-byte trailer. */
        expected += 16u;
#endif
        u32 got = 0;
        u32 hw = 0, mode = 0, fb = 0;
        int arc = 0;
        if (want_async) {
            arc = run_async_stream(fd, expected, achunk, adepth, ofd,
                                   &got, &hw, &mode, &fb);
        } else {
            while (got < expected) {
                u32 rem = expected - got;
                u32 chunk = rem > 65536u ? 65536u : rem;
                s64 n = bulk_xfer(fd, EP_IN, g_xfer_buf, chunk, 5000);
                if (n < 0) { err_str("ERROR: streamraw bulk IN rc="); out_s64(n); err_str("\n"); rc = 1; break; }
                if (n == 0) continue;
                if (ofd >= 0) sys_write((int)ofd, g_xfer_buf, (size_t)n);
                got += (u32)n;
            }
        }
        if (ofd >= 0) sys_close((int)ofd);
        u64 dt = now_us() - t0;
        out_str("STREAM_RAW ");
        if (!want_async) out_str("sync");
        else out_str(mode == 0u ? "async" : (mode == 1u ? "fallback" : "sync"));
        out_str(" ant=0x"); out_hex32(ant);
        out_str(" bw="); out_u64(bw);
        out_str(" tap="); out_u64(tap);
        if (want_async) {
            out_str(" chunk="); out_u64(achunk);
            out_str(" depth="); out_u64(adepth);
            out_str(" high_water="); out_u64(hw);
            if (fb) { out_str(" fallback_bytes="); out_u64(fb); }
        }
        out_str(" bytes="); out_u64(got);
        out_str(" in "); print_rate(got, dt);
        if (arc != 0) { out_str(" rc="); out_s64(arc); }
        out_str("\n");
        if (arc != 0) rc = 1;
    } else if (streq(op, "ant")) {
        /* ant [nf_hex] [n3|g3] — probe each RXDFE chain and print RMS */
        u32 nf = (argc >= 3) ? parse_hex(argv[2]) : 0u;
        int g3 = (argc >= 4) ? (argv[3][0] == 'g' || argv[3][0] == 'G') : 0;
        struct odji_rsp rsp;
        if (nf) {
            if (send_cmd_hdr(fd, CMD_SET_BW, 4u, 0, 0, 0, &rsp, 3000) != 0) { rc = 1; goto out; }
            if (rsp.len) bulk_read_exact(fd, g_xfer_buf, rsp.len, 3000);
            if (send_cmd_hdr(fd, CMD_TUNE_5G, nf, 0, 0, 0, &rsp, 3000) != 0) { rc = 1; goto out; }
            if (rsp.len) bulk_read_exact(fd, g_xfer_buf, rsp.len, 3000);
        }
        static const u32 n3m[] = { 0x04u, 0x08u };
        static const u32 g3m[] = { 0x01u, 0x02u, 0x04u, 0x08u };
        const u32 *masks = g3 ? g3m : n3m;
        int nm = g3 ? 4 : 2;
        u32 best = 0u, best_rms = 0u;
        for (int i = 0; i < nm; i++) {
            if (send_cmd_hdr(fd, CMD_IQ_CAPTURE, 0x00103100u, 0x0003c000u, masks[i], 0xffffu,
                             &rsp, 4000) != 0) continue;
            if (rsp.len > sizeof(g_xfer_buf) ||
                bulk_read_exact(fd, g_xfer_buf, rsp.len, 5000) != 0) { rc = 1; goto out; }
            u32 rms = chain_rms_x10_cli(g_xfer_buf, rsp.len, 0u);
            out_str("mask=0x"); out_hex32(masks[i]); out_str(" rms="); out_u64(rms); out_str("\n");
            if (rms > best_rms) { best_rms = rms; best = masks[i]; }
        }
        out_str("BEST mask=0x"); out_hex32(best); out_str(" rms="); out_u64(best_rms); out_str("\n");
    } else if (streq(op, "antsurvey")) {
        /* antsurvey [nf_hex] [n3|g3] — every single chain + every 2-chain pair. */
        u32 nf = (argc >= 3) ? parse_hex(argv[2]) : 0u;
        int g3 = (argc >= 4) ? (argv[3][0] == 'g' || argv[3][0] == 'G') : 0;
        struct odji_rsp rsp;
        if (nf) {
            if (send_cmd_hdr(fd, CMD_SET_BW, 4u, 0, 0, 0, &rsp, 3000) != 0) { rc = 1; goto out; }
            if (rsp.len) bulk_read_exact(fd, g_xfer_buf, rsp.len, 3000);
            if (send_cmd_hdr(fd, CMD_TUNE_5G, nf, 0, 0, 0, &rsp, 3000) != 0) { rc = 1; goto out; }
            if (rsp.len) bulk_read_exact(fd, g_xfer_buf, rsp.len, 3000);
        }
        static const u32 n3single[] = { 0x04u, 0x08u };
        static const u32 g3single[] = { 0x01u, 0x02u, 0x04u, 0x08u };
        static const u32 n3pair[] = { 0x0cu };
        static const u32 g3pair[] = { 0x03u, 0x05u, 0x09u, 0x06u, 0x0au, 0x0cu };
        const u32 *single = g3 ? g3single : n3single;
        const u32 *pair   = g3 ? g3pair : n3pair;
        int ns = g3 ? 4 : 2, np = g3 ? 6 : 1;
        out_str("ANTSURVEY target="); out_str(g3 ? "g3" : "n3"); out_str("\n");
        for (int pass = 0; pass < 2; pass++) {
            int cnt = pass ? np : ns;
            const u32 *list = pass ? pair : single;
            for (int i = 0; i < cnt; i++) {
                u32 best0 = 0, best1 = 0, best_max = 0;
                s64 best_corr = 0, best_sign = 0;
                for (int tries = 0; tries < 3; tries++) {
                    if (send_cmd_hdr(fd, CMD_IQ_CAPTURE, 0x00103100u, 0x0003c000u,
                                     list[i], 0xffffu, &rsp, 4000) != 0) break;
                    if (rsp.len > sizeof(g_xfer_buf) ||
                        bulk_read_exact(fd, g_xfer_buf, rsp.len, 5000) != 0) { rc = 1; goto out; }
                    u32 r0 = chain_rms_x10_cli(g_xfer_buf, rsp.len, 0u);
                    u32 r1 = pass ? chain_rms_x10_cli(g_xfer_buf, rsp.len, 1u) : 0u;
                    s64 corr = 0, sign = 0;
                    if (pass) {
                        u64 p0 = 0, p1 = 0; s64 dot = 0; int sgn = 1;
                        if (pair_stats_cli(g_xfer_buf, rsp.len, &p0, &p1, &dot, &sgn) == 0 && p0 && p1) {
                            int sh = 0;
                            while (((p0 >> sh) > 0xffffffffULL) || ((p1 >> sh) > 0xffffffffULL)) sh++;
                            u32 q0 = isqrt32_cli((u32)(p0 >> sh));
                            u32 q1 = isqrt32_cli((u32)(p1 >> sh));
                            u64 den = (u64)q0 * (u64)q1;
                            corr = den ? ((dot >> sh) * 1000) / (s64)den : 0;
                            if (corr > 1000) corr = 1000;
                            if (corr < -1000) corr = -1000;
                            sign = sgn;
                        }
                    }
                    u32 rmax = r1 > r0 ? r1 : r0;
                    if (rmax >= best_max) {
                        best_max = rmax; best0 = r0; best1 = r1;
                        best_corr = corr; best_sign = sign;
                    }
                }
                out_str("mask=0x"); out_hex32(list[i]);
                out_str(pass ? " pair" : " single");
                out_str(" rms0="); out_u64(best0);
                out_str(" rms1="); out_u64(best1);
                if (pass) {
                    out_str(" corr="); out_s64(best_corr);
                    out_str(" sign="); out_s64(best_sign);
                }
                out_str("\n");
            }
        }
    } else if (streq(op, "demods8")) {
        /* demods8 [total_hex] [ant_mask] [word] [outfile|-] [--dcache]
         * --dcache sets a3 bit 25: ask the hook for its D-cache window (only meaningful
         * with a hook built -DODJI_M7_DCACHE=1; an old hook ignores the bit). */
        u32 total = (argc >= 3) ? parse_hex(argv[2]) : 0x00040000u;
        u32 ant   = (argc >= 4) ? parse_hex(argv[3]) : 0x04u;
        u32 word  = (argc >= 5) ? parse_dec(argv[4]) : 0u;
        const char *outpath = (argc >= 6) ? argv[5] : NULL;
        int dcache = 0;
        for (int i = 2; i < argc; i++) if (streq(argv[i], "--dcache")) dcache = 1;
        if (outpath && streq(outpath, "--dcache")) outpath = NULL;
        if (total > sizeof(g_xfer_buf)) total = sizeof(g_xfer_buf);
        struct odji_rsp rsp;
        u64 t0 = now_us();
        if (send_cmd_hdr(fd, CMD_IQ_DEMOD_S8, total, ant, 4u,
                         (word & 1u) | (dcache ? (1u << 25) : 0u),
                         &rsp, 5000) != 0) { rc = 1; goto out; }
        if (rsp.len == 0u && rsp.status == 0xe0000005u) {
            out_str("DEMOD_S8: hook refused the D-cache window (0xe0000005); "
                    "run without --dcache or check the ring-placement rule\n");
            rc = 1;
            goto out;
        }
        if (rsp.len > sizeof(g_xfer_buf) ||
            bulk_read_exact(fd, g_xfer_buf, rsp.len, 20000) != 0) { rc = 1; goto out; }
        u64 dt = now_us() - t0;
        out_str("DEMOD_S8 ant=0x"); out_hex32(ant); out_str(" word="); out_u64(word);
        out_str(dcache ? " dcache=1" : " dcache=0");
        out_str(" bytes="); out_u64(rsp.len); out_str(" in "); print_rate(rsp.len, dt); out_str("\n");
        if (outpath && !streq(outpath, "-")) {
            if (write_file_all(outpath, g_xfer_buf, rsp.len) != 0) { rc = 1; goto out; }
            out_str(" -> "); out_str(outpath); out_str("\n");
        }
    } else if (streq(op, "hold")) {
        u32 mode = 2u;
        if (argc >= 3) {
            if (streq(argv[2], "on")) mode = 1u;
            else if (streq(argv[2], "off")) mode = 0u;
            else if (streq(argv[2], "status")) mode = 2u;
            else { err_str("Usage: s2_usb3_ctl hold [on|off|status]\n"); rc = 2; goto out; }
        }
        struct odji_rsp rsp;
        u32 res[4] = {0};
        if (send_cmd_hdr(fd, CMD_SEARCH_HOLD, mode, (mode == 1u) ? 1u : 0u, 0u, 0u, &rsp, 3000) != 0 ||
            rsp.len > sizeof(res) ||
            bulk_read_exact(fd, (u8 *)res, rsp.len, 3000) != 0) { rc = 1; goto out; }
        out_str("HOLD active="); out_u64(res[0]);
        out_str(" status=0x"); out_hex32(rsp.status);
        out_str(" branch=0x"); out_hex32(res[1]);
        out_str(" clamp=0x"); out_hex32(res[2]);
        out_str(" rxpwr=0x"); out_hex32(res[3]); out_str("\n");
        if (rsp.status != 0) rc = 1;
    } else if (streq(op, "gain") && argc >= 3) {
        u32 db = 0u, slow_dc = 0u;
        if (streq(argv[2], "stock")) db = 0u;
        else if (argv[2][0] >= '0' && argv[2][0] <= '9') db = parse_dec(argv[2]);
        else { err_str("Usage: s2_usb3_ctl gain <db_dec|stock> [slowdc|stockdc]\n"); rc = 2; goto out; }
        if (argc >= 4) {
            if (streq(argv[3], "slowdc")) slow_dc = 1u;
            else if (streq(argv[3], "stockdc")) slow_dc = 0u;
            else { err_str("Usage: s2_usb3_ctl gain <db_dec|stock> [slowdc|stockdc]\n"); rc = 2; goto out; }
        }
        struct odji_rsp rsp;
        u32 res[4] = {0};
        if (send_cmd_hdr(fd, CMD_SET_GAIN, db, slow_dc, 0u, 0u, &rsp, 3000) != 0 ||
            rsp.len > sizeof(res) ||
            bulk_read_exact(fd, (u8 *)res, rsp.len, 3000) != 0) { rc = 1; goto out; }
        out_str("GAIN db="); out_u64(res[0]);
        out_str(" slow_dc="); out_u64(res[1]);
        out_str(" status=0x"); out_hex32(rsp.status);
        out_str(" tbl0_a=0x"); out_hex32(res[2]);
        out_str(" tbl0_b=0x"); out_hex32(res[3]); out_str("\n");
        if (rsp.status != 0) rc = 1;
    } else if (streq(op, "restore")) {
        struct odji_rsp rsp;
        u32 rb = 0;
        if (send_cmd_hdr(fd, CMD_RESTORE_DIGITAL, 0, 0, 0, 0, &rsp, 3000) != 0 ||
            bulk_read_exact(fd, (u8 *)&rb, 4, 3000) != 0) { rc = 1; goto out; }
        out_str("RESTORE_DIGITAL status=0x"); out_hex32(rsp.status);
        out_str(" scan_bw=0x"); out_hex32(rb); out_str("\n");
    } else if (streq(op, "bench")) {
        u32 total = (argc >= 3) ? parse_hex(argv[2]) : 0x00800000u; /* 8 MiB */
        u32 src   = (argc >= 4) ? parse_hex(argv[3]) : 0x731d8000u;
        u64 t0 = now_us();
        struct odji_rsp rsp;
        if (send_cmd_hdr(fd, CMD_BENCH_TX, total, src, 0, 0, &rsp, 5000) != 0) { rc = 1; goto out; }
        u32 got = 0;
        while (got < rsp.len) {
            u32 rem = rsp.len - got;
            u32 chunk = rem > 65536u ? 65536u : rem;
            s64 n = bulk_xfer(fd, EP_IN, g_xfer_buf, chunk, 5000);
            if (n < 0) { err_str("ERROR: bench bulk IN\n"); rc = 1; goto out; }
            got += (u32)n;
        }
        u64 dt = now_us() - t0;
        out_str("BENCH src=0x"); out_hex32(src); out_str(" bytes="); out_u64(got);
        out_str(" in "); print_rate(got, dt); out_str("\n");
    } else if (streq(op, "bench-async")) {
        /* bench-async [addr_hex] [bytes_hex] [chunk_dec] [depth_dec]
         *
         * Streams CMD_BENCH_TX from `addr` with `depth` bulk-IN URBs of
         * `chunk` bytes posted.  This is the chunk x depth sweep from
         * findings/sdr/urb-pool.md: one command, no firmware change. */
        u32 src   = (argc >= 3) ? parse_hex(argv[2]) : 0x731d8000u;
        u32 total = (argc >= 4) ? parse_hex(argv[3]) : 0x00800000u;
        u32 chunk = (argc >= 5) ? parse_dec(argv[4]) : 8192u;
        u32 depth = (argc >= 6) ? parse_dec(argv[5]) : 8u;
        struct odji_rsp rsp;
        u32 got = 0, hw = 0, mode = 0, fb = 0;
        u64 t0, dt;
        int arc;

        if (send_cmd_hdr(fd, CMD_BENCH_TX, total, src, 0, 0, &rsp, 5000) != 0) {
            rc = 1; goto out;
        }
        t0 = now_us();
        arc = run_async_stream(fd, rsp.len, chunk, depth, -1, &got, &hw, &mode, &fb);
        dt = now_us() - t0;

        out_str("BENCH_ASYNC src=0x"); out_hex32(src);
        out_str(" bytes="); out_u64(got); out_str("/"); out_u64(rsp.len);
        out_str(" chunk="); out_u64(chunk); out_str(" depth="); out_u64(depth);
        out_str(" high_water="); out_u64(hw);
        out_str(" mode=");
        out_str(mode == 0u ? "async" : (mode == 1u ? "fallback" : "sync"));
        if (fb) { out_str(" fallback_bytes="); out_u64(fb); }
        out_str(" in "); print_rate(got, dt);
        if (arc != 0) { out_str(" rc="); out_s64(arc); }
        out_str("\n");
        if (arc != 0) rc = 1;
    } else if (streq(op, "febench")) {
        /* On-die fm_fe_m7 benchmark: cycles/sample and the real-time ceiling.
         * febench [iters_dec] [samples_hex] */
        u32 iters = (argc >= 3) ? parse_dec(argv[2]) : 4u;
        u32 nsamp = (argc >= 4) ? parse_hex(argv[3]) : 16384u;
        u32 fmode = (argc >= 5) ? parse_dec(argv[4]) : 0u;   /* 0=runs, 2=copy-only, 3=process-copy */
        struct odji_rsp rsp;
        struct {
            u32 samples;
            u32 iterations;
            u32 cycles;
            u32 tick_ms;
            u32 sync_edges;
            u32 last_cvbs;
        } rep = {0u, 0u, 0u, 0u, 0u, 0u};
        if (send_cmd_hdr(fd, CMD_FM_FE_BENCH, iters, nsamp, fmode, 0, &rsp, 10000) != 0 ||
            bulk_read_exact(fd, (u8 *)&rep, rsp.len, 5000) != 0) { rc = 1; goto out; }
        u32 total_samples = rep.samples * rep.iterations;
        u32 cyc = rep.cycles;
        /* cycles/sample in 1/100 units (integer print, no float in this tool) */
        u32 cps_x100 = total_samples ? (u32)(((u64)cyc * 100u) / total_samples) : 0u;
        out_str("FM_FE_BENCH samples="); out_u64(rep.samples);
        out_str(" iters="); out_u64(rep.iterations);
        out_str(" cycles="); out_u64(cyc);
        out_str(" tick_ms="); out_u64(rep.tick_ms);
        u32 clk_mhz = rep.tick_ms ? (u32)((u64)cyc / (u64)rep.tick_ms / 1000u) : 0u;
        out_str(" -> AP core clock ~"); out_u64(clk_mhz); out_str(" MHz\n");
        out_str(" sync_edges="); out_u64(rep.sync_edges);
        out_str(" last_cvbs="); out_hex32((u32)rep.last_cvbs);
        out_str("\n");
        out_str("  cycles/sample="); out_u64(cps_x100 / 100u); out_str("."); out_u64(cps_x100 % 100u);
        /* Min core clock (MHz) for real time at 15.36 / 7.68 MSPS:
         * cps * fs(Hz) / 1e6 */
        u32 mhz_1536 = (u32)(((u64)cps_x100 * 15360000u / 100u) / 1000000u);
        u32 mhz_768  = (u32)(((u64)cps_x100 * 7680000u / 100u) / 1000000u);
        out_str("  -> needs ~"); out_u64(mhz_1536); out_str(" MHz @ 15.36 MSPS, ");
        out_u64(mhz_768); out_str(" MHz @ 7.68 MSPS\n");
    } else {
        err_str("Unknown op\n");
        rc = 2;
    }

out:
    {
        u32 iface = IFACE_BULK10;
        sys_ioctl(fd, USBDEVFS_RELEASEINTERFACE, &iface);
    }
    sys_close(fd);
    return rc;
}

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
