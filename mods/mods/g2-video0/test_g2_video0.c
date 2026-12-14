#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define ODJI_G2_VIDEO0_TEST
#include "g2_video0.c"

int main(void)
{
    uint32_t *src = calloc(ODJI_CANVAS_W * ODJI_CANVAS_H, sizeof(uint32_t));
    uint32_t *dst = calloc(G2V_OUT_W * G2V_OUT_H, sizeof(uint32_t));
    assert(src && dst);

    /* Place distinct pixels at corners and center (including alpha=0 to verify 0xFF forcing) */
    src[0] = 0x00112233u;
    src[ODJI_CANVAS_W - 1] = 0x00445566u;
    src[(ODJI_CANVAS_H - 1) * ODJI_CANVAS_W + (ODJI_CANVAS_W - 1)] = 0x00AABBCCu;

    g2v_scale_3x_argb(dst, src);

    /* Top-left 3x3 block */
    for (int dy = 0; dy < 3; dy++)
        for (int dx = 0; dx < 3; dx++)
            assert(dst[dy * G2V_OUT_W + dx] == 0xFF112233u);

    /* Top-right 3x3 block */
    for (int dy = 0; dy < 3; dy++)
        for (int dx = 0; dx < 3; dx++)
            assert(dst[dy * G2V_OUT_W + (G2V_OUT_W - 3 + dx)] == 0xFF445566u);

    /* Bottom-right 3x3 block */
    for (int dy = 0; dy < 3; dy++)
        for (int dx = 0; dx < 3; dx++)
            assert(dst[(G2V_OUT_H - 3 + dy) * G2V_OUT_W + (G2V_OUT_W - 3 + dx)] == 0xFFAABBCCu);

    free(src);
    free(dst);
    printf("test_g2_video0: PASS (3x 640x360 -> 1920x1080 full-screen ARGB)\n");
    return 0;
}
