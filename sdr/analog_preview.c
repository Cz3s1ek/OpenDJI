/*
 * Continuous host preview of an already available, contiguous baseband stream.
 * Input on stdin, P6 image stream on stdout, diagnostics on stderr. No device I/O.
 */
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "fm_cvbs_demod.h"

enum format { IQ16, PAIR0, PAIR1, IQ8, PHASE8 };
enum { N = 2048, OUT_H = 480 };
static fm_cvbs_demod_t demod;
static uint8_t input[N * 8];
static int16_t iq[N * 2];
static uint8_t rgb[OUT_H][CVBS_OUT_W * 3];

static int usage(void)
{
    fprintf(stderr,
        "usage: analog_preview iq16|pair0|pair1|iq8|phase8 15360000|7680000 "
        "[--pal|--ntsc] [--mono] [--invert] [--partial]\n"
        "stdin: signed interleaved I,Q (16-bit little-endian or 8-bit), "
        "dual I0,Q0,I1,Q1 (16-bit LE), or signed FM phase bytes\n"
        "stdout: PPM frames, 640x480. --partial permits a diagnostic strip at EOF.\n");
    return 2;
}

static int16_t le16(const uint8_t *p)
{
    int v = p[0] | ((int)p[1] << 8);
    if (v >= 32768) v -= 65536;
    /* Bound both products and their sum in the demodulator's int32 dot product. */
    return (int16_t)(v == -32768 ? -32767 : v);
}

static void push(enum format fmt, unsigned stride, unsigned count, uint32_t seq)
{
    if (fmt == PHASE8) {
        fm_cvbs_push_phase_i8(&demod, (const int8_t *)input, count, seq);
    } else if (fmt == IQ8) {
        fm_cvbs_push_i8(&demod, (const int8_t *)input, count, seq);
    } else {
        for (unsigned i = 0; i < count; ++i) {
            const uint8_t *p = input + i * stride + (fmt == PAIR1 ? 4 : 0);
            iq[2*i] = le16(p);
            iq[2*i+1] = le16(p+2);
        }
        fm_cvbs_push_i16(&demod, iq, count, seq);
    }
}

static void render_line(int y, const uint32_t *src)
{
    for (unsigned x = 0; x < CVBS_OUT_W; ++x) {
        rgb[y][3*x]   = (uint8_t)(src[x] >> 16);
        rgb[y][3*x+1] = (uint8_t)(src[x] >> 8);
        rgb[y][3*x+2] = (uint8_t)src[x];
    }
}

static int emit(int height, int partial)
{
    if (fprintf(stdout, "P6\n%s%d %d\n255\n", partial ? "# PARTIAL: scanlines only\n" : "",
                CVBS_OUT_W, height) < 0 ||
        fwrite(rgb, sizeof rgb[0], (size_t)height, stdout) != (size_t)height ||
        fflush(stdout) == EOF) {
        fprintf(stderr, "preview output failed\n");
        return -1;
    }
    return 0;
}

/* Two V-syncs with a plausible period, enough real rows and matching geometry.
 * A short first capture can trip frames_completed without a full field. */
static int complete(const fm_cvbs_demod_t *d, int previous_height)
{
    int h = d->out_h;
    if (d->vsync_count < 2 || (h != 240 && h != 288) || h != previous_height ||
        d->rows_last_field * 4 < h * 3) return 0;
    uint32_t expected = h == 288 ? d->sample_rate_hz / 50u :
                        (uint32_t)((uint64_t)d->sample_rate_hz * 1001u / 60000u);
    uint32_t tolerance = expected / 25u;
    return d->vsync_gap_samples >= expected - tolerance &&
           d->vsync_gap_samples <= expected + tolerance;
}

/* Diagnostic strips have no absolute vertical position. Require sync on at
 * least half the expected lines, even for an incomplete first field. */
static int strip(const fm_cvbs_demod_t *d)
{
    if (d->hsync_count < 32 || d->vsync_count > 1 ||
        (uint64_t)d->hsync_count * d->sample_rate_hz * 2 < d->sample_pos * 15625u)
        return 0;
    int rows = 0;
    if (!d->vsync_count && d->line_unplaced && !d->stage_lost) {
        int first = (d->stage_head - d->stage_n + CVBS_STAGE_LINES) % CVBS_STAGE_LINES;
        for (int i = 0; i < d->stage_n; ++i)
            render_line(rows++, d->stage + ((first + i) % CVBS_STAGE_LINES) * CVBS_OUT_W);
    } else {
        int current = 0;
        for (int i = 0; i < d->out_h; ++i) current += !!d->row_written[i];
        /* The next field can already have replaced part of the last one. */
        int available = 0;
        for (int i = 0; i < d->out_h; ++i)
            available += d->row_prev[i] && !d->row_written[i];
        for (int i = 0; i < d->out_h; ++i) {
            int keep = current >= available ? d->row_written[i] :
                       (d->row_prev[i] && !d->row_written[i]);
            if (keep) render_line(rows++, d->fb + i * CVBS_OUT_W);
        }
    }
    return rows >= 32 ? rows : 0;
}

int main(int argc, char **argv)
{
    if (argc < 3) return usage();
    const char *names[] = {"iq16", "pair0", "pair1", "iq8", "phase8"};
    const unsigned strides[] = {4, 8, 8, 2, 1};
    unsigned f = 0;
    while (f < 5 && strcmp(argv[1], names[f])) ++f;
    if (f == 5) return usage();
    unsigned stride = strides[f];
    uint32_t rate = !strcmp(argv[2], "15360000") ? 15360000u :
                    !strcmp(argv[2], "7680000") ? 7680000u : 0;
    if (!rate) return usage();
    cvbs_std_t standard = CVBS_STD_AUTO;
    int color = 1, invert = 0, partial = 0;
    for (int i = 3; i < argc; ++i) {
        if (!strcmp(argv[i], "--pal") && standard == CVBS_STD_AUTO) standard = CVBS_STD_PAL;
        else if (!strcmp(argv[i], "--ntsc") && standard == CVBS_STD_AUTO) standard = CVBS_STD_NTSC;
        else if (!strcmp(argv[i], "--mono")) color = 0;
        else if (!strcmp(argv[i], "--invert")) invert = 1;
        else if (!strcmp(argv[i], "--partial")) partial = 1;
        else return usage();
    }
    fm_cvbs_init(&demod, rate, color);
    fm_cvbs_set_std(&demod, standard);
    demod.invert_fm = invert;
    uint32_t seq = 0;
    uint64_t frames = 0, samples = 0, next_log = rate;
    for (;;) {
        size_t bytes = fread(input, 1, N * stride, stdin);
        if (ferror(stdin)) { perror("preview input"); return 2; }
        if (!bytes) break;
        if (bytes % stride) {
            fprintf(stderr, "truncated %s sample at end of input\n", names[f]);
            return 2;
        }
        int prev_h = demod.out_h;
        uint32_t before = demod.frames_completed;
        push((enum format)f, stride, (unsigned)(bytes / stride), seq++);
        samples += bytes / stride;
        if (before != demod.frames_completed && complete(&demod, prev_h)) {
            for (int y = 0; y < OUT_H; ++y)
                render_line(y, demod.fb + (y * demod.out_h / OUT_H) * CVBS_OUT_W);
            if (emit(OUT_H, 0)) return 2;
            if (frames++ == 0)
                fprintf(stderr, "first_field=%s rows=%u color=%d\n",
                    demod.out_h == 288 ? "PAL" : "NTSC", demod.rows_last_field, demod.color_locked);
        }
        if (samples >= next_log) {
            fprintf(stderr, "samples=%" PRIu64 " frames=%" PRIu64 " hsync=%u vsync=%u\n",
                    samples, frames, demod.hsync_count, demod.vsync_count);
            next_log += rate;
        }
    }
    fprintf(stderr, "end samples=%" PRIu64 " frames=%" PRIu64 " hsync=%u vsync=%u\n",
            samples, frames, demod.hsync_count, demod.vsync_count);
    if (frames) return 0;
    if (partial) {
        int rows = strip(&demod);
        if (rows) {
            fprintf(stderr, "partial_rows=%d no complete field\n", rows);
            return emit(rows, 1) ? 2 : 3;
        }
    }
    fprintf(stderr, "no complete field\n");
    return 1;
}
