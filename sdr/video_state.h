/*
 * video_state.h — tiny pure helpers for the daemon's sticky analog video.
 *
 * The daemon must not flash the spectrum/meters canvas whenever the FM-CVBS
 * demod loses lock for one capture window.  Once a field has been decoded the
 * video stays sticky until the channel/search/digital state is reset.
 */
#ifndef ODJI_VIDEO_STATE_H
#define ODJI_VIDEO_STATE_H

/* Keep video sticky once locked; a fresh lock also makes it sticky. */
static inline int odji_video_use_video(int sticky, int live)
{
    return (sticky || live) ? 1 : 0;
}

/* In video mode publish only when a field completed.  Before the first lock
 * (or when the caller explicitly wants meters) publish every canvas tick. */
static inline int odji_video_render_now(int use_video, int field_new)
{
    return (field_new || !use_video) ? 1 : 0;
}

/* ---- Retune fence ----
 * A frequency change while a video frame is retained must not flash the
 * spectrum/meters canvas: the last picture stays on screen (with a RETUNING
 * marker) until the new channel locks or the fence expires.  The daemon owns
 * the clock; these helpers are pure decisions and are host-tested. */

/* Arm on a frequency change: only while a frame is retained and the fence
 * timeout is non-zero (0 disables the fence: legacy flash-to-meters). */
static inline int odji_fence_arm(int have_frame, int fence_ms)
{
    return (have_frame && fence_ms != 0) ? 1 : 0;
}

/* Advance the fence one capture window: a lock or an expiry resolves it,
 * otherwise the retained frame stays held. */
static inline int odji_fence_step(int fence, int locked, int expired)
{
    if (!fence) return 0;
    return (locked || expired) ? 0 : 1;
}

/* HUD repaint due?  While the fence holds, repaint the RETUNING marker at
 * most every period_us so the elapsed-time readout keeps moving. */
static inline int odji_fence_hud_due(int fence, unsigned long long now,
                                     unsigned long long last,
                                     unsigned long long period_us)
{
    return (fence && (now - last) >= period_us) ? 1 : 0;
}

#endif /* ODJI_VIDEO_STATE_H */
