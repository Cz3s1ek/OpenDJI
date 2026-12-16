/*
 * pigeon_sdr_daemon.c — High-speed async USB 3.0 bulk Pigeon (ZV900 / Goggles 2)
 * 5.8 GHz Analog FPV SDR receiver + NTSC/PAL FM-CVBS demodulator + 640x360 ARGB
 * SHM publisher + analog.status / analog.cmd IPC.
 *
 * Claims Pigeon's free USB 3.0 SuperSpeed bulk interface 10 (ep_in 0x8b,
 * /dev/usb-ffs/bulk10 on Pigeon), drains continuous 15.36 MSPS FM_S8 streams
 * using an 8-deep async USBDEVFS URB ring so USB RX never stalls while
 * fm_cvbs_push_phase_i8() demodulates, and publishes 640x360 ARGB frames into
 * /data/local/tmp/odji/sdr-canvas.shm (for mod_g2_video0.so VIDEO0 or
 * mod_sdr_view.so).
 *
 * Build (freestanding static ARM64):
 *   clang --target=aarch64-linux-gnu -mcpu=cortex-a53 -mtune=cortex-a55 -O3 \
 *     -fno-stack-protector -ffreestanding -fno-builtin -nostdlib -static \
 *     -fuse-ld=lld -Wl,--build-id=none -Wl,-z,noseparate-code -Wl,-z,max-page-size=4096 \
 *     -Isdr -o sdr/pigeon_sdr_daemon sdr/pigeon_sdr_daemon.c sdr/fm_cvbs_demod.c
 */

#include <stdint.h>
#include <stddef.h>
#include "fm_cvbs_demod.h"
#include "canvas_shm.h"

typedef uint8_t  u8;
typedef int8_t   i8;
typedef uint32_t u32;
typedef int32_t  i32;
typedef uint64_t u64;
typedef int64_t  i64;

/* Linux aarch64 syscalls */
#define SYS_ioctl         29
#define SYS_ftruncate     46
#define SYS_openat        56
#define SYS_close         57
#define SYS_read          63
#define SYS_write         64
#define SYS_exit_group    94
#define SYS_nanosleep     101
#define SYS_clock_gettime 113
#define SYS_setsid        157
#define SYS_munmap        215
#define SYS_clone         220
#define SYS_mmap          222

#define AT_FDCWD (-100)
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR   2
#define O_CREAT  0100
#define O_TRUNC  01000
#define PROT_RW  3
#define MAP_SHARED 1
#define CLOCK_MONOTONIC 1
#define SIGCHLD  17
#define EAGAIN_  11
#define EINTR_   4

/* usbfs ioctl numbers (aarch64) */
#define USBDEVFS_SUBMITURB        0x8038550aUL
#define USBDEVFS_DISCARDURB       0x0000550bUL
#define USBDEVFS_REAPURBNDELAY    0x4008550dUL
#define USBDEVFS_CLAIMINTERFACE   0x8004550fUL
#define USBDEVFS_RELEASEINTERFACE 0x80045510UL
#define USBDEVFS_URB_TYPE_BULK    3U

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

struct timespec { i64 tv_sec; i64 tv_nsec; };

#define PIGEON_BULK_IFACE 10U   /* f10 -> ffs.bulk10 */
#define PIGEON_BULK_EP_IN 0x8bU /* Bulk IN 1024 B SuperSpeed */
#define USB_NBUFS         16U
#define USB_URB_SZ        15360U

static inline i64 sc1(i64 n, i64 a0) {
    register i64 x8 __asm__("x8") = n;
    register i64 x0 __asm__("x0") = a0;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory");
    return x0;
}

static inline i64 sc2(i64 n, i64 a0, i64 a1) {
    register i64 x8 __asm__("x8") = n;
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1) : "memory");
    return x0;
}

static inline i64 sc3(i64 n, i64 a0, i64 a1, i64 a2) {
    register i64 x8 __asm__("x8") = n;
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x2 __asm__("x2") = a2;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory");
    return x0;
}

static inline i64 sc4(i64 n, i64 a0, i64 a1, i64 a2, i64 a3) {
    register i64 x8 __asm__("x8") = n;
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x2 __asm__("x2") = a2;
    register i64 x3 __asm__("x3") = a3;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory");
    return x0;
}

static inline i64 sc5(i64 n, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4) {
    register i64 x8 __asm__("x8") = n;
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x2 __asm__("x2") = a2;
    register i64 x3 __asm__("x3") = a3;
    register i64 x4 __asm__("x4") = a4;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4) : "memory");
    return x0;
}

static inline i64 sc6(i64 n, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
    register i64 x8 __asm__("x8") = n;
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x2 __asm__("x2") = a2;
    register i64 x3 __asm__("x3") = a3;
    register i64 x4 __asm__("x4") = a4;
    register i64 x5 __asm__("x5") = a5;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory");
    return x0;
}

void *memset(void *s, int c, size_t n) {
    u8 *p = (u8 *)s;
    while (n--) *p++ = (u8)c;
    return s;
}

void *memcpy(void *dst, const void *src, size_t n) {
    u8 *d = (u8 *)dst;
    const u8 *s = (const u8 *)src;
    while (n--) *d++ = *s++;
    return dst;
}

static u64 xstrlen(const char *s) { u64 n = 0; while (s[n]) n++; return n; }

static int xstreq(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return *a == '\0' && *b == '\0';
}

static char *append_str(char *dst, const char *end, const char *s) {
    while (*s && dst < end) *dst++ = *s++;
    return dst;
}

static char *append_u32(char *dst, const char *end, u32 v) {
    char tmp[12];
    int t = 0;
    if (v == 0) {
        if (dst < end) *dst++ = '0';
        return dst;
    }
    while (v > 0) { tmp[t++] = (char)('0' + (v % 10U)); v /= 10U; }
    while (t > 0 && dst < end) *dst++ = tmp[--t];
    return dst;
}

static char *append_i32(char *dst, const char *end, i32 v) {
    if (v < 0) {
        if (dst < end) *dst++ = '-';
        return append_u32(dst, end, (u32)(-v));
    }
    return append_u32(dst, end, (u32)v);
}

static void log_str(const char *s) { sc3(SYS_write, 2, (i64)s, (i64)xstrlen(s)); }

static void log_u32(u32 v) {
    char b[16];
    char *e = append_u32(b, b + sizeof(b), v);
    sc3(SYS_write, 2, (i64)b, (i64)(e - b));
}

static u32 parse_u32(const char *s) {
    u32 v = 0;
    while (*s >= '0' && *s <= '9') v = v * 10U + (u32)(*s++ - '0');
    return v;
}

static const char *find_substr(const char *hay, const char *needle) {
    u64 nlen = xstrlen(needle);
    if (nlen == 0) return hay;
    for (const char *p = hay; *p; p++) {
        u64 i = 0;
        while (i < nlen && p[i] == needle[i]) i++;
        if (i == nlen) return p;
    }
    return NULL;
}

static void path_join(char *out, u32 cap, const char *dir, const char *name) {
    char *p = out, *end = out + cap - 1U;
    p = append_str(p, end, dir);
    if (p > out && p[-1] != '/' && p < end) *p++ = '/';
    p = append_str(p, end, name);
    *p = '\0';
}

static void write_status_file(const char *dir, u32 freq_mhz, cvbs_std_t std,
                              u32 fps, u32 kbps, int color, u32 rows,
                              i32 snr_db, int locked) {
    char path[256], tmp[256], buf[384];
    path_join(path, sizeof(path), dir, "analog.status");
    path_join(tmp, sizeof(tmp), dir, "analog.status.tmp");
    const char *std_s = (std == CVBS_STD_NTSC) ? "ntsc" : (std == CVBS_STD_PAL) ? "pal" : "auto";
    char *p = buf, *end = buf + sizeof(buf) - 1U;
    p = append_str(p, end, "mode=ANALOG\ndie=pigeon\nfreq_mhz=");
    p = append_u32(p, end, freq_mhz);
    p = append_str(p, end, "\nstd=");
    p = append_str(p, end, std_s);
    p = append_str(p, end, "\nfps=");
    p = append_u32(p, end, fps);
    p = append_str(p, end, "\nmbps=");
    p = append_u32(p, end, kbps / 1000U);
    p = append_str(p, end, ".");
    p = append_u32(p, end, (kbps % 1000U) / 100U);
    p = append_str(p, end, "\ncolor=");
    p = append_u32(p, end, (u32)(color ? 1 : 0));
    p = append_str(p, end, "\nrows=");
    p = append_u32(p, end, rows);
    p = append_str(p, end, "\nsnr_db=");
    p = append_i32(p, end, snr_db);
    p = append_str(p, end, "\nlocked=");
    p = append_u32(p, end, (u32)(locked ? 1 : 0));
    p = append_str(p, end, "\n");
    *p = '\0';

    int fd = (int)sc4(SYS_openat, AT_FDCWD, (i64)path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd >= 0) {
        sc3(SYS_write, fd, (i64)buf, (i64)(p - buf));
        sc1(SYS_close, fd);
    }
    (void)tmp;
}

static void write_nf_req(const char *dir, u32 freq_mhz) {
    if (freq_mhz < 5470U || freq_mhz > 5969U) return;
    u32 nf = 2284U + (freq_mhz - 5470U);
    char path[256], buf[32];
    path_join(path, sizeof(path), dir, "pigeon_nf.req");
    char *p = append_u32(buf, buf + sizeof(buf) - 2U, nf);
    *p++ = '\n';
    int fd = (int)sc4(SYS_openat, AT_FDCWD, (i64)path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd >= 0) {
        sc3(SYS_write, fd, (i64)buf, (i64)(p - buf));
        sc1(SYS_close, fd);
    }
}

static void poll_cmd_file(const char *dir, fm_cvbs_demod_t *demod, u32 *freq_mhz, int *stop_req) {
    char path[256], buf[256];
    path_join(path, sizeof(path), dir, "analog.cmd");
    int fd = (int)sc4(SYS_openat, AT_FDCWD, (i64)path, O_RDWR, 0);
    if (fd < 0) return;
    i64 n = sc3(SYS_read, fd, (i64)buf, (i64)(sizeof(buf) - 1U));
    if (n > 0) {
        sc2(SYS_ftruncate, fd, 0);
    }
    sc1(SYS_close, fd);
    if (n <= 0) return;
    buf[n] = '\0';

    const char *fp = find_substr(buf, "freq ");
    if (fp) {
        u32 f = parse_u32(fp + 5);
        if (f >= 5470U && f <= 5969U && f != *freq_mhz) {
            *freq_mhz = f;
            write_nf_req(dir, f);
            log_str("[pigeon_sdr] cmd freq="); log_u32(f); log_str("\n");
        }
    }
    if (find_substr(buf, "std ntsc")) {
        fm_cvbs_set_std(demod, CVBS_STD_NTSC);
    } else if (find_substr(buf, "std pal")) {
        fm_cvbs_set_std(demod, CVBS_STD_PAL);
    } else if (find_substr(buf, "std auto")) {
        fm_cvbs_set_std(demod, CVBS_STD_AUTO);
    }
    if (find_substr(buf, "stop")) {
        *stop_req = 1;
    }
}

static void render_unlocked_snow(u32 *dst, const i8 *phase, u32 n_samps, u32 tick) {
    if (n_samps < 256U) return;
    u32 idx = (tick * 131U) % n_samps;
    u32 stride = 7U;
    for (u32 p = 0; p < ODJI_CANVAS_PIXELS; p++) {
        i32 s = (i32)phase[idx];
        i32 y = 96 + (s / 2);
        if (y < 12) y = 12; else if (y > 220) y = 220;
        u32 g = (u32)y;
        dst[p] = 0xFF000000U | (g << 16) | (g << 8) | g;
        idx += stride;
        if (idx >= n_samps) idx -= n_samps;
    }
}

static fm_cvbs_demod_t g_demod;
static u32 g_canvas_px[ODJI_CANVAS_PIXELS];
static u8  g_urb_buf[USB_NBUFS][USB_URB_SZ] __attribute__((aligned(4096)));
static struct usbdevfs_urb g_urbs[USB_NBUFS];
static u8  g_urb_state[USB_NBUFS];  /* 0=free, 1=inflight, 2=done */
static u32 g_urb_seq[USB_NBUFS];
static u32 g_urb_actual[USB_NBUFS];

static int submit_urb(int ufd, u32 slot, u32 seq) {
    struct usbdevfs_urb *u = &g_urbs[slot];
    memset(u, 0, sizeof(*u));
    u->type = USBDEVFS_URB_TYPE_BULK;
    u->endpoint = PIGEON_BULK_EP_IN;
    u->buffer = g_urb_buf[slot];
    u->buffer_length = (int)USB_URB_SZ;
    u->usercontext = (void *)(u64)slot;
    g_urb_seq[slot] = seq;
    g_urb_actual[slot] = 0U;
    if (sc3(SYS_ioctl, ufd, (i64)USBDEVFS_SUBMITURB, (i64)u) < 0) return -1;
    g_urb_state[slot] = 1U;
    return 0;
}

static void xdup3(int oldfd, int newfd) {
    register i64 x8 __asm__("x8") = 24;
    register i64 x0 __asm__("x0") = oldfd;
    register i64 x1 __asm__("x1") = newfd;
    register i64 x2 __asm__("x2") = 0;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory");
}

static void daemonize_self(const char *log_path) {
    i64 pid = sc5(SYS_clone, SIGCHLD, 0, 0, 0, 0);
    if (pid < 0) return;
    if (pid > 0) sc1(SYS_exit_group, 0);
    sc1(SYS_setsid, 0);
    int nfd = (int)sc4(SYS_openat, AT_FDCWD, (i64)"/dev/null", O_RDWR, 0);
    if (nfd >= 0) {
        xdup3(nfd, 0);
        xdup3(nfd, 1);
        if (nfd > 2) sc1(SYS_close, nfd);
    }
    int lfd = (int)sc4(SYS_openat, AT_FDCWD, (i64)log_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (lfd >= 0) {
        xdup3(lfd, 2);
        if (lfd > 2) sc1(SYS_close, lfd);
    }
}

int c_main(int argc, char **argv) {
    const char *usb_path = NULL;
    const char *odji_dir = "/data/local/tmp/odji";
    u32 freq_mhz = 5804U;
    u32 bench_sec = 0U;
    int do_daemon = 0;
    u32 sample_rate = 15360000U;
    int enable_color = 1;
    cvbs_std_t std = CVBS_STD_AUTO;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (xstreq(a, "-d") || xstreq(a, "--daemon")) {
            do_daemon = 1;
        } else if (xstreq(a, "--ntsc")) {
            std = CVBS_STD_NTSC;
        } else if (xstreq(a, "--pal")) {
            std = CVBS_STD_PAL;
        } else if (xstreq(a, "--auto")) {
            std = CVBS_STD_AUTO;
        } else if (xstreq(a, "--7m68")) {
            sample_rate = 7680000U;
            enable_color = 0;
        } else if (xstreq(a, "--freq") && i + 1 < argc) {
            freq_mhz = parse_u32(argv[++i]);
        } else if (xstreq(a, "--bench") && i + 1 < argc) {
            bench_sec = parse_u32(argv[++i]);
        } else if (xstreq(a, "--dir") && i + 1 < argc) {
            odji_dir = argv[++i];
        } else if (!usb_path && a[0] == '/') {
            usb_path = a;
        } else if (usb_path && a[0] >= '0' && a[0] <= '9') {
            u32 v = parse_u32(a);
            if (v >= 5470U && v <= 5969U) freq_mhz = v;
        }
    }

    if (!usb_path) {
        log_str("usage: pigeon_sdr_daemon [-d] [--ntsc|--pal|--auto] [--7m68] [--freq MHz] [--bench sec] [--dir path] <usb_devnode>\n");
        return 1;
    }

    if (do_daemon) {
        char logp[256];
        path_join(logp, sizeof(logp), odji_dir, "pigeon-daemon.log");
        daemonize_self(logp);
    }

    char shmp[256];
    path_join(shmp, sizeof(shmp), odji_dir, "sdr-canvas.shm");
    int shm_fd = (int)sc4(SYS_openat, AT_FDCWD, (i64)shmp, O_RDWR | O_CREAT, 0666);
    if (shm_fd < 0) { log_str("open sdr-canvas.shm failed\n"); return 2; }
    sc2(SYS_ftruncate, shm_fd, (i64)sizeof(odji_canvas_shm_t));
    i64 shm_map = sc6(SYS_mmap, 0, (i64)sizeof(odji_canvas_shm_t),
                      PROT_RW, MAP_SHARED, shm_fd, 0);
    if (shm_map < 0 && shm_map > -4096) { log_str("mmap sdr-canvas.shm failed\n"); return 3; }
    volatile odji_canvas_shm_t *shm = (volatile odji_canvas_shm_t *)shm_map;

    fm_cvbs_init(&g_demod, sample_rate, enable_color);
    fm_cvbs_set_std(&g_demod, std);

    int ufd = (int)sc4(SYS_openat, AT_FDCWD, (i64)usb_path, O_RDWR, 0);
    if (ufd < 0) { log_str("open usb devnode failed\n"); return 4; }
    u32 iface = PIGEON_BULK_IFACE;
    if (sc3(SYS_ioctl, ufd, (i64)USBDEVFS_CLAIMINTERFACE, (i64)&iface) < 0) {
        log_str("claim interface 10 failed\n");
        sc1(SYS_close, ufd);
        return 5;
    }

    /* Prime async 8-URB ring */
    u32 submit_seq = 0U, head_seq = 0U;
    for (u32 s = 0U; s < USB_NBUFS; s++) {
        g_urb_state[s] = 0U;
        if (submit_urb(ufd, s, submit_seq++) < 0) {
            log_str("initial SUBMITURB failed\n");
            goto out;
        }
    }

    log_str("[pigeon_sdr] async USB3 bulk10 (16x15360 B, ep 0x8b) live -> sdr-canvas.shm\n");

    struct timespec idle_ts = {0, 200000}; /* 0.2 ms */
    struct timespec t_start = {0, 0}, t_last = {0, 0};
    sc2(SYS_clock_gettime, CLOCK_MONOTONIC, (i64)&t_start);
    t_last = t_start;

    u64 win_bytes = 0U, total_bytes = 0U;
    u32 demod_seq = 1U, pub_frames = 0U, last_pub_sec = 0U, last_completed = 0U;
    u32 snow_tick = 0U, empty_loops = 0U;
    i64 last_lock_sec = -10;
    int stop_req = 0;

    while (!stop_req) {
        struct timespec t_now = {0, 0};
        sc2(SYS_clock_gettime, CLOCK_MONOTONIC, (i64)&t_now);

        /* 1. Reap all completed URBs */
        int reaped_any = 0;
        for (;;) {
            struct usbdevfs_urb *r = NULL;
            i64 rc = sc3(SYS_ioctl, ufd, (i64)USBDEVFS_REAPURBNDELAY, (i64)&r);
            if (rc == 0 && r) {
                reaped_any = 1;
                u32 slot = (u32)(u64)r->usercontext;
                if (slot < USB_NBUFS) {
                    if (r->status < 0) {
                        log_str("[pigeon_sdr] URB error\n");
                        stop_req = 1;
                        break;
                    }
                    g_urb_actual[slot] = (r->actual_length > 0) ? (u32)r->actual_length : 0U;
                    g_urb_state[slot] = 2U;
                }
                continue;
            }
            if (rc < 0 && rc != -EAGAIN_ && rc != -EINTR_) {
                log_str("[pigeon_sdr] REAPURB fatal\n");
                stop_req = 1;
            }
            break;
        }

        /* 2. Consume head_seq in strict FIFO order and immediately resubmit */
        int consumed_any = 0;
        for (;;) {
            u32 hslot = head_seq & (USB_NBUFS - 1U);
            if (g_urb_state[hslot] != 2U || g_urb_seq[hslot] != head_seq) break;
            consumed_any = 1;
            u32 n = g_urb_actual[hslot];
            if (n > 0U) {
                win_bytes += n;
                total_bytes += n;
                fm_cvbs_push_phase_i8(&g_demod, (const i8 *)g_urb_buf[hslot], n, demod_seq++);
                if (g_demod.frames_completed != last_completed) {
                    last_completed = g_demod.frames_completed;
                    if (g_demod.hsync_locked && g_demod.rows_last_field >= 180U) {
                        fm_cvbs_blit_640x360(&g_demod, g_canvas_px, ODJI_CANVAS_W);
                        odji_canvas_shm_publish(shm, 1U, freq_mhz,
                                                (odji_i32)g_demod.est_snr_db, 0U,
                                                g_demod.color_locked ? 100U : 80U,
                                                g_canvas_px);
                        pub_frames++;
                        last_lock_sec = t_now.tv_sec;
                    }
                }
                if (!g_demod.hsync_locked && (t_now.tv_sec - last_lock_sec) >= 2 &&
                    (head_seq % 64U) == 0U && n >= 256U) {
                    render_unlocked_snow(g_canvas_px, (const i8 *)g_urb_buf[hslot], n, snow_tick++);
                    odji_canvas_shm_publish(shm, 1U, freq_mhz,
                                            (odji_i32)g_demod.est_snr_db, 0U,
                                            10U, g_canvas_px);
                }
            }
            g_urb_state[hslot] = 0U;
            if (submit_urb(ufd, hslot, submit_seq++) < 0) {
                log_str("[pigeon_sdr] resubmit URB failed\n");
                stop_req = 1;
                break;
            }
            head_seq++;
        }

        if (!reaped_any && !consumed_any) {
            empty_loops++;
            if (empty_loops > 100U) { /* >20 ms gap between CMD_STREAM chunks -> reset line PLL */
                fm_cvbs_reset_line(&g_demod);
                demod_seq += 2U;
                empty_loops = 0U;
            }
            sc2(SYS_nanosleep, (i64)&idle_ts, 0);
        } else {
            empty_loops = 0U;
        }

        if (t_now.tv_sec > t_last.tv_sec) {
            i64 dt_ns = (t_now.tv_sec - t_last.tv_sec) * 1000000000LL +
                        (t_now.tv_nsec - t_last.tv_nsec);
            u64 dt_ms = (dt_ns > 1000000LL) ? (u64)(dt_ns / 1000000LL) : 1000ULL;
            u32 kbps = (u32)(win_bytes / dt_ms);
            u32 fps = pub_frames - last_pub_sec;
            last_pub_sec = pub_frames;
            win_bytes = 0U;
            t_last = t_now;

            poll_cmd_file(odji_dir, &g_demod, &freq_mhz, &stop_req);
            write_status_file(odji_dir, freq_mhz, g_demod.detected_std, fps, kbps,
                              g_demod.color_locked, g_demod.rows_last_field,
                              (i32)g_demod.est_snr_db, g_demod.hsync_locked);

            log_str("[pigeon_sdr] fps="); log_u32(fps);
            log_str(" total="); log_u32(pub_frames);
            log_str(" kBps="); log_u32(kbps);
            log_str(" lock="); log_u32((u32)(g_demod.hsync_locked ? 1 : 0));
            log_str(" color="); log_u32((u32)(g_demod.color_locked ? 1 : 0));
            log_str(" rows="); log_u32(g_demod.rows_last_field);
            log_str(" MB="); log_u32((u32)(total_bytes >> 20));
            log_str("\n");

            if (bench_sec > 0U && (u32)(t_now.tv_sec - t_start.tv_sec) >= bench_sec) {
                break;
            }
        }
    }

out:
    for (u32 s = 0U; s < USB_NBUFS; s++) {
        if (g_urb_state[s] == 1U) {
            sc3(SYS_ioctl, ufd, (i64)USBDEVFS_DISCARDURB, (i64)&g_urbs[s]);
        }
    }
    sc3(SYS_ioctl, ufd, (i64)USBDEVFS_RELEASEINTERFACE, (i64)&iface);
    sc1(SYS_close, ufd);
    sc2(SYS_munmap, shm_map, (i64)sizeof(odji_canvas_shm_t));
    sc1(SYS_close, shm_fd);
    return 0;
}

__attribute__((naked)) void _start(void) {
    __asm__ volatile(
        "mov x0, sp\n"
        "ldr x0, [x0]\n"
        "add x1, sp, #8\n"
        "bl  c_main\n"
        "mov x8, #94\n"
        "svc #0\n"
    );
}
