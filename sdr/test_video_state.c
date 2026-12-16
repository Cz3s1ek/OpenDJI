/* Host test for video_state.h — sticky analog video decisions. */
#include <stdio.h>
#include "video_state.h"

static int fails;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s\n", msg); fails++; } } while (0)

int main(void)
{
    CHECK(odji_host16_gap(1000, 18000, 245760) == 15360, "one millisecond gap");
    CHECK(!odji_host16_gap(0, 18000, 245760), "first capture");
    CHECK(!odji_host16_gap(1000, 15000, 245760), "overlap");
    CHECK(!odji_host16_gap(1000, 300000, 245760), "long interruption");
    /* Before the first lock: meters canvas, render every tick. */
    CHECK(odji_video_use_video(0, 0) == 0, "pre-lock is meters");
    CHECK(!odji_video_render_loop(1, 1, 1), "no second AP8 publish");
    CHECK(!odji_video_render_loop(1, 0, 1), "no duplicate during hold");
    CHECK(odji_video_render_loop(0, 0, 1), "meters before AP8 lock");
    CHECK(odji_video_render_loop(1, 1, 0), "buffered file route publishes");
    CHECK(odji_video_render_now(0, 0) == 1, "meters render every tick");
    CHECK(odji_video_render_now(0, 1) == 1, "meters render on field too");

    /* Fresh lock: video, render on the new field. */
    CHECK(odji_video_use_video(0, 1) == 1, "fresh lock is video");
    CHECK(odji_video_render_now(1, 1) == 1, "video renders on new field");
    CHECK(odji_video_render_now(1, 0) == 0, "video holds without a new field");

    /* Sticky after a transient unlock: still video, no meters fallback. */
    CHECK(odji_video_use_video(1, 0) == 1, "sticky holds video on unlock");
    CHECK(odji_video_render_now(1, 0) == 0, "sticky does not repaint meters");
    CHECK(odji_video_render_now(1, 1) == 1, "sticky repaints on new field");

    /* Retune fence arms only with a retained frame and a non-zero timeout. */
    CHECK(odji_fence_arm(1, 4000) == 1, "fence arms on retained frame");
    CHECK(odji_fence_arm(0, 4000) == 0, "no fence without a retained frame");
    CHECK(odji_fence_arm(1, 0) == 0, "fence_ms 0 disables the fence");

    /* The fence holds while the new channel is unlocked and unexpired. */
    CHECK(odji_fence_step(1, 0, 0) == 1, "fence holds during retune");
    /* A lock resolves it: video resumes on the new channel. */
    CHECK(odji_fence_step(1, 1, 0) == 0, "lock resolves the fence");
    /* Expiry resolves it: the meters canvas returns. */
    CHECK(odji_fence_step(1, 0, 1) == 0, "expiry resolves the fence");
    CHECK(odji_fence_step(1, 1, 1) == 0, "lock wins over expiry");
    /* An idle fence stays idle. */
    CHECK(odji_fence_step(0, 0, 0) == 0, "idle fence stays idle");

    /* The RETUNING HUD repaints at most every period while held. */
    CHECK(odji_fence_hud_due(1, 300000ull, 0ull, 250000ull) == 1, "hud due after period");
    CHECK(odji_fence_hud_due(1, 100000ull, 0ull, 250000ull) == 0, "hud not due early");
    CHECK(odji_fence_hud_due(0, 900000ull, 0ull, 250000ull) == 0, "no hud when idle");

    if (fails) { printf("video_state host test: %d FAIL\n", fails); return 1; }
    printf("video_state host test: ALL PASS\n");
    return 0;
}
