/* flock_redirect.c — LD_PRELOAD stub for the G3 MB debug tools.
 *
 * duss_shell (libduml_util lock_client) hardcodes its per-host lock at
 * /tmp/dji_mb_ctrl_<mach>_<host>.flock — but the G3's hardened kernel denies
 * the su domain any write to /tmp (mount denied, setenforce denied, plain
 * touch denied). This stub rewrites only /tmp/... paths to
 * /data/local/tmp/... so the debug tools can run from an adb root shell.
 *
 * 100% syscall-based (no stdio/pthread/dirent): the repo's bionic trap
 * finding says any preload lib touching that machinery deadlocks the host
 * on API 28. Also do not call the intercepted open/openat recursively —
 * go straight to SYS_openat.
 *
 * Build (in the opendji-mods-builder image):
 *   aarch64-linux-android28-clang -O2 -Wall -fPIC -shared \
 *       -o flock_redirect.so flock_redirect.c
 * Run:
 *   LD_PRELOAD=/data/local/tmp/flock_redirect.so duss_shell ...
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdarg.h>

#define SYS_openat 56
#define SYS_faccessat 48
#define AT_FDCWD -100

typedef long ssize_t;

static long sys_openat(int dirfd, const char *path, int flags, int mode) {
    register long x8 __asm__("x8") = SYS_openat;
    register long x0 __asm__("x0") = (long)dirfd;
    register long x1 __asm__("x1") = (long)path;
    register long x2 __asm__("x2") = flags;
    register long x3 __asm__("x3") = mode;
    __asm__ volatile("svc 0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3)
                     : "memory", "cc");
    return x0;
}

static unsigned slen(const char *s) {
    unsigned n = 0;
    while (s[n]) n++;
    return n;
}

/* Two rewrites, both for the G3 MB debug tools run from an adb root shell:
 * 1. /tmp/foo       -> /data/local/tmp/foo   (the hardened kernel denies su
 *      every write to /tmp; duss_shell's lock_client needs its flock there)
 * 2. /system/etc/dji.json -> /data/local/tmp/dji.json
 *      (read-only rootfs; a patched copy carrying the mb_channel section the
 *      stock G3 dji.json lacks lets duss_event_create_client initialise its
 *      rmlsync channel attr) */
/* returns 1 when `in` was rewritten into `out` */
static int rewrite_tmp(const char *in, char *out, unsigned outsz) {
    static const char prefix[] = "/tmp/";
    static const char newbase[] = "/data/local/tmp/";
    unsigned i;
    for (i = 0; i < sizeof(prefix) - 1; i++)
        if (in[i] != prefix[i])
            return 0;
    /* don't rewrite a bare "/tmp" without trailing content */
    if (in[sizeof(prefix) - 1] == '\0')
        return 0;
    unsigned base = sizeof(newbase) - 1, j = sizeof(prefix) - 1, k = 0;
    while (newbase[k] && k < outsz) { out[k] = newbase[k]; k++; }
    if (k != base) return 0;
    while (in[j] && k < outsz - 1) out[k++] = in[j++];
    if (k >= outsz - 1) return 0;
    out[k] = '\0';
    return 1;
}

/* Shared rewrite logic returns the alternate path or 0. */
static const char *redirect_path(const char *in, char *buf, unsigned bufsz) {
    static const char djijson[] = "/system/etc/dji.json";
    static const char rtrjson[] = "/system/etc/router.json";
    if (!in) return 0;
    unsigned i;
    for (i = 0; i < sizeof(djijson); i++)
        if (in[i] != djijson[i]) break;
    if (i == sizeof(djijson)) return "/data/local/tmp/dji.json";
    for (i = 0; i < sizeof(rtrjson); i++)
        if (in[i] != rtrjson[i]) break;
    if (i == sizeof(rtrjson)) return "/data/local/tmp/router.json";
    if (rewrite_tmp(in, buf, bufsz)) return buf;
    return 0;
}

int faccessat(int dirfd, const char *pathname, int mode) {
    char buf[256];
    const char *alt = redirect_path(pathname, buf, sizeof(buf));
    register long x8 __asm__("x8") = SYS_faccessat;
    register long x0 __asm__("x0") = (long)dirfd;
    register long x1 __asm__("x1") = (long)(alt ? alt : pathname);
    register long x2 __asm__("x2") = mode;
    __asm__ volatile("svc 0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory", "cc");
    return (int)x0;
}

int access(const char *pathname, int mode) {
    return faccessat(-100 /*AT_FDCWD*/, pathname, mode);
}

int openat(int dirfd, const char *pathname, int flags, ...) {
    int mode = 0;
    if (flags & (0100 /*O_CREAT*/)) {
        va_list ap;
        va_start(ap, flags);
        mode = va_arg(ap, int);
        va_end(ap);
    }
    static const char djijson[] = "/system/etc/dji.json";
    static const char djijson_new[] = "/data/local/tmp/dji.json";
    static const char rtrjson[] = "/system/etc/router.json";
    static const char rtrjson_new[] = "/data/local/tmp/router.json";
    if (pathname) {
        unsigned i;
        for (i = 0; i < sizeof(djijson); i++)
            if (pathname[i] != djijson[i]) break;
        if (i == sizeof(djijson))
            return (int)sys_openat(dirfd, djijson_new, flags, mode);
        for (i = 0; i < sizeof(rtrjson); i++)
            if (pathname[i] != rtrjson[i]) break;
        if (i == sizeof(rtrjson))
            return (int)sys_openat(dirfd, rtrjson_new, flags, mode);
    }
    char buf[256];
    if (pathname && rewrite_tmp(pathname, buf, sizeof(buf)))
        return (int)sys_openat(dirfd, buf, flags, mode);
    return (int)sys_openat(dirfd, pathname, flags, mode);
}

int open(const char *pathname, int flags, ...) {
    int mode = 0;
    if (flags & (0100 /*O_CREAT*/)) {
        va_list ap;
        va_start(ap, flags);
        mode = va_arg(ap, int);
        va_end(ap);
    }
    static const char djijson[] = "/system/etc/dji.json";
    static const char djijson_new[] = "/data/local/tmp/dji.json";
    static const char rtrjson[] = "/system/etc/router.json";
    static const char rtrjson_new[] = "/data/local/tmp/router.json";
    if (pathname) {
        unsigned i;
        for (i = 0; i < sizeof(djijson); i++)
            if (pathname[i] != djijson[i]) break;
        if (i == sizeof(djijson))
            return (int)sys_openat(AT_FDCWD, djijson_new, flags, mode);
        for (i = 0; i < sizeof(rtrjson); i++)
            if (pathname[i] != rtrjson[i]) break;
        if (i == sizeof(rtrjson))
            return (int)sys_openat(AT_FDCWD, rtrjson_new, flags, mode);
    }
    char buf[256];
    if (pathname && rewrite_tmp(pathname, buf, sizeof(buf)))
        return (int)sys_openat(AT_FDCWD, buf, flags, mode);
    return (int)sys_openat(AT_FDCWD, pathname, flags, mode);
}
