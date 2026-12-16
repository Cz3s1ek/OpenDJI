/* Four independent rows in the SIMD lanes. Each chroma IIR still advances
 * one pixel at a time. Only full-length, no-history colour rows qualify.
 * Private to the single-decoder AP8 build. */
#include <arm_neon.h>

enum { CVBS_BATCH_MAX = 1024 };
typedef struct {
    const fm_cvbs_demod_t *grid;
    unsigned count;
    uint32_t *dst[4];
    float blank[4], scale[4], bc[4], bs[4], gain[4], flip[4];
    float samples[4][CVBS_BATCH_MAX];
} cvbs_batch;

static inline float32x4_t sample4(const float32x4_t *s, int i, float t)
{
    return vfmaq_n_f32(s[i], s[i+1] - s[i], t);
}

static inline uint32x4_t byte4(float32x4_t v)
{
    return vminq_u32(vcvtq_u32_f32(v * 255.0f + 0.5f), vdupq_n_u32(255));
}

static __attribute__((noinline)) void pixel_batch(const cvbs_batch *job)
{
    const fm_cvbs_demod_t *d = job->grid;
    float32x4_t s[CVBS_BATCH_MAX];
    uint32x4_t rgba[CVBS_OUT_W];
    /* Transpose once. Both the half-cycle taps and the centre sample can
     * then be loaded with ordinary contiguous vector loads. */
    for (int i = 0; i < (d->px_min_len+3)/4*4; i += 4) {
        float32x4x4_t r;
        for (int k = 0; k < 4; ++k)
            r.val[k] = vld1q_f32(job->samples[k]+i);
        vst4q_f32((float *)(s+i), r);
    }
    const float32x4_t blank = vld1q_f32(job->blank), scale = vld1q_f32(job->scale);
    const float32x4_t bc = vld1q_f32(job->bc), bs = vld1q_f32(job->bs);
    const float32x4_t gain = vld1q_f32(job->gain), flip = vld1q_f32(job->flip);
    float32x4_t u = vdupq_n_f32(0), v = u;
    for (int x = 0; x < CVBS_OUT_W; ++x) {
        float32x4_t c = (sample4(s, d->px_idx[x], d->px_frac[x])-blank)*scale;
        float32x4_t a = (sample4(s, d->px_ip[x], d->px_fpf[x])-blank)*scale;
        float32x4_t b = (sample4(s, d->px_in[x], d->px_fnf[x])-blank)*scale;
        float32x4_t y = 0.5f*c + 0.25f*(a+b);
        float32x4_t ru = vfmaq_n_f32(bs*d->lo_sin[x], bc, d->lo_cos[x]);
        float32x4_t rv = vfmaq_n_f32(-bs*d->lo_cos[x], bc, d->lo_sin[x]);
        float32x4_t chroma = gain*(c-y);
        u = vfmaq_n_f32(0.30f*(chroma*ru), u, 0.70f);
        v = vfmaq_n_f32(0.30f*(-chroma*(rv*flip)), v, 0.70f);
        uint32x4_t red = byte4(vfmaq_n_f32(y, v, 1.140f));
        uint32x4_t green = byte4(vfmsq_n_f32(vfmsq_n_f32(y, u, 0.395f), v, 0.581f));
        uint32x4_t blue = byte4(vfmaq_n_f32(y, u, 2.032f));
        rgba[x] = vdupq_n_u32(0xff000000u) | (red << 16) | (green << 8) | blue;
    }
    for (int x = 0; x < CVBS_OUT_W; x += 4) {
        uint32x4x4_t out = vld4q_u32((const uint32_t *)(rgba+x));
        for (unsigned k = 0; k < job->count; ++k)
            vst1q_u32(job->dst[k]+x, out.val[k]);
    }
}

static cvbs_batch batches[2];
static unsigned current;
static int batching;

#ifdef ODJI_CVBS_WORKER
/* One producer (the daemon), one pixel worker. State 0 = free, 1/2 = slot
 * owned by the worker, 3 = sleeping worker. The producer owns the other
 * slot. No worker survives the freestanding daemon's exit_group(). */
static unsigned state __attribute__((aligned(64)));
static unsigned char pixel_stack[65536] __attribute__((aligned(16)));
static int worker_enabled;

static void worker_futex(unsigned op, unsigned val)
{
    register unsigned long x0 __asm__("x0") = (unsigned long)&state;
    register unsigned long x1 __asm__("x1") = op;
    register unsigned long x2 __asm__("x2") = val;
    register unsigned long x3 __asm__("x3") = 0;
    register unsigned long x8 __asm__("x8") = 98; /* futex */
    __asm__ volatile("svc 0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x8) : "memory");
}

static __attribute__((used,noreturn)) void pixel_worker(void)
{
    for (;;) {
        unsigned val = 0;
        for (int i = 0; i < 65000 && !val; ++i)
            val = __atomic_load_n(&state, __ATOMIC_ACQUIRE);
        if (!val && __atomic_compare_exchange_n(&state, &val, 3, 0,
                                               __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            val = 3;
        if (val == 3) {
            worker_futex(128, 3); /* FUTEX_WAIT_PRIVATE */
            continue;
        }
        pixel_batch(&batches[val-1]);
        __atomic_store_n(&state, 0, __ATOMIC_RELEASE);
    }
}

/* No libc, TLS or heap. The child enters with a fresh aligned stack. */
static __attribute__((naked)) long spawn_worker(unsigned long flags, void *top)
{
    __asm__ volatile("mov x8, #220\n"
                     "svc 0\n"
                     "cbz x0, pixel_worker\n"
                     "ret\n");
}

#ifdef ODJI_CVBS_PIN
static int bind_cpu(unsigned long mask)
{
    register unsigned long x0 __asm__("x0") = 0;
    register unsigned long x1 __asm__("x1") = sizeof(mask);
    register unsigned long x2 __asm__("x2") = (unsigned long)&mask;
    register unsigned long x8 __asm__("x8") = 122;
    __asm__ volatile("svc 0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x8) : "memory");
    return (int)x0;
}
#endif
int cvbs_start_worker(void)
{
    if (worker_enabled) return 1;
#ifdef ODJI_CVBS_PIN
    if (bind_cpu(2)) return 0;
#endif
    worker_enabled = spawn_worker(0x50f00, pixel_stack + sizeof pixel_stack) > 0;
#ifdef ODJI_CVBS_PIN
    if (bind_cpu(1)) return 0;
#endif
    return worker_enabled;
}

static void wait_worker(void)
{
    unsigned val;
    do {
        val = __atomic_load_n(&state, __ATOMIC_ACQUIRE);
    } while (val == 1 || val == 2);
}
#endif

static void submit_batch(void)
{
    cvbs_batch *job = &batches[current];
    if (!job->count) return;
#ifdef ODJI_CVBS_WORKER
    if (worker_enabled) {
        wait_worker();
        unsigned old = __atomic_exchange_n(&state, current+1, __ATOMIC_ACQ_REL);
        if (old == 3) worker_futex(129, 1); /* FUTEX_WAKE_PRIVATE */
        current ^= 1u;
        batches[current].count = 0;
        return;
    }
#endif
    pixel_batch(job);
    job->count = 0;
}

static void drain_batches(void)
{
    submit_batch();
#ifdef ODJI_CVBS_WORKER
    if (worker_enabled) wait_worker();
#endif
}

static void queue_row(fm_cvbs_demod_t *d, uint32_t *dst, float blank,
                      float scale, float bc, float bs, float gain, int flip)
{
    cvbs_batch *job = &batches[current];
    unsigned k = job->count++;
    job->grid = d;
    job->dst[k] = dst;
    job->blank[k] = blank;
    job->scale[k] = scale;
    job->bc[k] = bc;
    job->bs[k] = bs;
    job->gain[k] = gain;
    job->flip[k] = flip ? -1 : 1;
    for (int i = 0; i < d->px_min_len; ++i) job->samples[k][i] = d->line_buf[i];
    if (job->count == 4) submit_batch();
}
