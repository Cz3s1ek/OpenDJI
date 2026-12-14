# `mod_g2_video0` — Direct `VIDEO0` Hardware Plane Renderer for DJI Goggles 2 (`ZV900`)

Renders the live 640×360 ARGB canvas from `/data/local/tmp/odji/sdr-canvas.shm`
directly onto the Goggles 2 hardware **`VIDEO0` plane (`plane_id = 4`)**
underneath the stock Embedded Wizard `GRAP0` OSD/UI layer.

## How it works

1. Waits for `mod_display_hook.so` to capture the active `display_handle` via
   `odji_display_hook_get_handle()`.
2. Resolves `libduml_fb.so` (`fb_mem_init`, `fb_pixfmt_get_id_by_name`,
   `fb_mem_alloc_with_info`, `fb_mem_free`) and `libduml_hal.so`
   (`duss_hal_display_aquire_plane`, `duss_hal_display_release_plane`).
3. Allocates two double-buffered `1920×1080` `DUSS_PIXFMT_ARGB8_I32` (`20014` on
   ZV900) ION framebuffers and acquires `VIDEO0` (`plane_id = 4`, `type = 6`
   explicit id).
4. Polls `/data/local/tmp/odji/sdr-canvas.shm` (seqlock `odji_canvas_shm_read`),
   upscales `640×360 → 1920×1080` (`g2v_scale_3x_argb`), and flips via
   `odji_display_hook_push_direct(4, &fb[flip])`.

## Build & Host Test

```sh
cd mods/mods/g2-video0
./build.sh
gcc -Wall -Wextra -O2 test_g2_video0.c -o /tmp/test_g2_video0 && /tmp/test_g2_video0
```

## Disable at runtime

Create `/data/local/tmp/odji/g2-video0-off` to pause `VIDEO0` pushes without
unloading the mod.
