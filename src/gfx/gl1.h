/* GLES 1.x state tracker. The imp_gl* shims (src/runtime/imports_gl.c) call these with plain host
 * values; the tracker keeps GL state, turns each draw into transformed triangle-list vertices on the
 * CPU and, when a WebGPU device is attached (gl1_gpu_*), renders the frame through Dawn.
 * Without a device (ffd-headless) it tracks state only. */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t GLenum1;

void gl1_enable(GLenum1 cap, int on);
void gl1_client_state(GLenum1 array, int on);
void gl1_vertex_pointer(int size, GLenum1 type, int stride, const void *ptr);
void gl1_color_pointer(int size, GLenum1 type, int stride, const void *ptr);
void gl1_texcoord_pointer(int size, GLenum1 type, int stride, const void *ptr);
void gl1_normal_pointer(GLenum1 type, int stride, const void *ptr);
void gl1_color4f(float r, float g, float b, float a);
void gl1_matrix_mode(GLenum1 mode);
void gl1_load_identity(void);
void gl1_load_matrixf(const float *m);
void gl1_translatef(float x, float y, float z);
void gl1_push_matrix(void);
void gl1_pop_matrix(void);
void gl1_viewport(int x, int y, int w, int h);
void gl1_scissor(int x, int y, int w, int h);
void gl1_clear_color(float r, float g, float b, float a);
void gl1_clear(uint32_t mask);
void gl1_blend_func(GLenum1 src, GLenum1 dst);
void gl1_alpha_func(GLenum1 func, float ref);
void gl1_depth_func(GLenum1 func);
void gl1_depth_mask(int on);
void gl1_fogf(GLenum1 pname, float v);
void gl1_fogfv(GLenum1 pname, const float *v);
void gl1_tex_envi(GLenum1 target, GLenum1 pname, int v);
void gl1_tex_envfv(GLenum1 target, GLenum1 pname, const float *v);
void gl1_gen_textures(int n, uint32_t *out);
void gl1_delete_textures(int n, const uint32_t *names);
void gl1_shelf_map(unsigned battles);  /* the game loads a map, after so many battles since the start: what is on the shelf goes a few frames later, a battle's own textures stay for the next battle (gl1.cpp, "The shelf") */
int gl1_is_texture(uint32_t name);
void gl1_bind_texture(GLenum1 target, uint32_t name);
void gl1_tex_parameteri(GLenum1 target, GLenum1 pname, int v);
void gl1_tex_image_2d(GLenum1 target, int level, int ifmt, int w, int h, GLenum1 fmt, GLenum1 type, const void *px);
void gl1_mark_next_upload_map(int on);  /* the next compressed upload is a field map sheet (guest call stack contains LoadChipImage) */
void gl1_tex_pack_alt(int w, int h, const uint8_t *rgba, int kind, int is_auto);
uint32_t gl1_bound_texture(void);
int gl1_tex_has_alt(uint32_t name);
void gl1_tex_drop_alt(uint32_t name);  /* 1 = it has its pack version (or is gone) */
void gl1_tex_pack_alt_for(uint32_t name, int w, int h, const uint8_t *rgba, int kind, int is_auto);  /* pixpack_refresh: a texture's pack version */
int gl1_tex_pack_layout(uint32_t name, int *iw, int *ih);  /* its pack version's battle background layout (wsaxis.h PIXBG_*; PIXBG_OWN: with the picture's size) */
int gl1_tex_pack_active(uint32_t name);  /* Pixel mode draws this texture's pack version now (the same pick as record()) */  /* Pixel mode (pixpack.c): the bound texture's pack version (RGBA, its size) */
void gl1_compressed_tex_image_2d(GLenum1 target, int level, GLenum1 ifmt, int w, int h, int size, const void *data);
void gl1_draw_arrays(GLenum1 mode, int first, int count);
void gl1_draw_elements(GLenum1 mode, int count, GLenum1 type, const void *indices);
/* A host picture at this place of the frame, as the game would draw a 2D sprite (M 12-25, the menu's portraits): texture `tex` on the rectangle
 * x, y, w, h in the units of the matrices set now, tinted r g b a, straight alpha. The GL state is the one from before afterwards. */
void gl1_host_quad(uint32_t tex, float x, float y, float w, float h, float r, float g, float b, float a);
void gl1_host_quad_uv(uint32_t tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1, float r, float g, float b, float a);  /* the part u0, v0 .. u1, v1 of the picture */
void gl1_line_width(float w);

/* --- host side --- */
/* Create the WebGPU device. surface_desc: a wgpu::ChainedStruct describing the window surface
 * (SurfaceSourceXlibWindow / SurfaceSourceWaylandSurface / ...), or NULL for offscreen only.
 * Returns 0 on success. */
int gl1_gpu_init(const void *surface_desc, int width, int height);
int gl1_gpu_lost(void);  /* the GPU device is gone (driver reset, update, GPU switch): nothing is drawn any more */
/* Window (drawable) size in pixels changed. */
void gl1_gpu_resize(int width, int height);
/* Window surface went away (Android background) / came back with a new native window (surface_desc as for init). */
void gl1_gpu_surface_lost(void);
int gl1_gpu_surface_new(const void *surface_desc, int width, int height);
#ifdef __ANDROID__
/* Android destroys the native window on its UI thread, while a frame may be on its way to it: a present to a dead window loses the whole
 * device (a black picture until the app is restarted). gl1_gpu_window_gone (UI thread, before the window goes) waits for the frame that uses
 * the window now, at most `ms`, and stops later ones: returns 1 = nothing uses it any more. Every window has a number (_serial, read BEFORE
 * the window's pointer; _use: the surface made next belongs to it), so a frame never presents to a window that is gone */
int gl1_gpu_window_gone(int ms);
int gl1_gpu_window_serial(void);
void gl1_gpu_window_use(int serial);
#endif
/* Encode and submit everything the game drew since the last call, then present. */
void gl1_gpu_end_frame(void);
/* Write the last finished frame to a PNG file. Returns 0 on success. */
int gl1_gpu_screenshot(const char *png_path);
void gl1_gpu_shutdown(void);
/* Draw an RGBA8 image (straight alpha) over this frame at target pixel (x, y), top-left origin, unscaled.
 * Host UI (the name entry text box); call after the game's render, before gl1_gpu_end_frame. GL state is kept. */
void gl1_overlay_rgba(const uint8_t *rgba, int w, int h, int x, int y);
/* A plain colour rectangle over this frame (target pixels, straight alpha), e.g. to dim the game under a host menu. */
void gl1_overlay_fill(int x, int y, int w, int h, float r, float g, float b, float a);
/* Re-record the game's draws of the last finished frame (without its overlays) into this still-empty frame: a
 * paused game stays visible under a host menu without calling render(). Returns 0, or -1 if there is nothing. */
int gl1_replay_last_frame(void);
/* settings previews (W 12-20, owner: "use actual images"): a CPU copy of the game picture (window-sized, before host overlays), taken at
 * the end of the next frame after a request. gl1_capture returns the latest copy (RGBA, top row first) and its serial (0 = none yet) */
void gl1_capture_request(void);
void gl1_capture_cancel(void);
/* asynchronous copy (no wait): gl1_capture_async asks for the next gl1_gpu_end_frame's picture and returns its ticket; _get returns it
 * (RGBA, top row first) once the GPU is done, else NULL (*failed = 1: it never will be); _release frees it */
int gl1_capture_async(void);
const uint8_t *gl1_capture_async_get(int ticket, int *w, int *h, int *failed);
void gl1_capture_async_release(int ticket);
/* the same as 960x540, made on the graphics card (a dot = the mean of those below it): 2 MB to fetch at any window size. keep 0 / 1 (-1 = no): the whole frame also
 * stays on the card, and gl1_kept_part fetches a part of it later (its ticket; 0 = not there); gl1_kept_parts_drop gives both back */
int gl1_capture_async_small(int keep);
void gl1_capture_async_full(int ticket, int *w, int *h);  /* the size of the frame a ticket's picture is from; 0 = unknown */
int gl1_kept_part(int which, int x, int y, int w, int h);
void gl1_kept_parts_drop(void);
/* makes one of the things a small picture needs (keep: also those that hold the two whole frames), 2 to 3 ms each at 4K; 1 = made one, ask again next frame; 0 = all there */
int gl1_capture_small_prepare(int keep);
void gl1_hidden_next(void);  /* the next gl1_gpu_end_frame renders (and copies, if asked) but is not shown, and keeps the last shown frame for replay */
/* W 12-20: gl1_keep_next keeps the next frame (its draws and textures); gl1_replay_kept fills an empty frame with it, each draw's Pixel
 * mode texture chosen again by the current settings (with gl1_hidden_next: a picture of the last battle in today's art) */
int gl1_overlay_rgba_part(const uint8_t *rgba, int w, int h, int slot, int x0, int y0, int x1, int y1);  /* a kept overlay of the same size: only that part of it is sent, before the _keep with upload 0 of this frame; 0 = there is none in this size: send all */
void gl1_overlay_rgba_keep(const uint8_t *rgba, int w, int h, int x, int y, int slot, int upload);  /* W 12-20: a kept overlay; upload 0 = last time's pixels */
void gl1_rows(void (*par)(int n, int run, void (*fn)(void *user, int from, int to), void *user));  /* par_rows (par.h), for copying large parts */
void gl1_overlay_fade(float alpha);  /* the overlays drawn after this (gl1_overlay_rgba, _keep) that strong, 0..1; the caller sets it back to 1 */
/* W 12-23: pictures the settings menu keeps on the graphics card (slot 0 .. GL1_LAYERS - 1) and places anew every frame. _put uploads one, _draw shows the part
 * u0..u1, v0..v1 of it at a rectangle of the window, alpha 0..1; _has: it is there in this size */
#define GL1_LAYERS 540
#define GL1_LAYER_MAP 256  /* the map page's pictures: its window, and the pieces of a map close up (mappage.c); the menu's own are counted from 0 (settings_menu.inc) */
#define GL1_LAYER_NEWS 519    /* the rows of "What's new" and its bar's handle (newspage.c): 21 */
#define GL1_LAYER_BEASTS 513  /* the bestiary's big pictures: of the monster shown and of those the next press may ask for (beastpage.c) */
int gl1_overlay_layer_has(int slot, int w, int h);
void gl1_overlay_layer_put(int slot, const uint8_t *rgba, int w, int h);
int gl1_overlay_layer_part(int slot, const uint8_t *rgba, int w, int h, int x0, int y0, int x1, int y1);  /* only that part of a picture w x h that is there; 0 = there is none in this size */
void gl1_overlay_layer_draw(int slot, float x, float y, float w, float h, float u0, float v0, float u1, float v1, float alpha);
void gl1_keep_next(int slot);   /* slot 0 / 1: the battle background in the pixel art / the 1.2.0 art (its draws are replayed as kept) */
int gl1_kept(int slot);
int gl1_replay_kept(int slot);
const uint8_t *gl1_capture(int *w, int *h, int *serial);
/* Present with vsync (FIFO) or without (immediate). Default: on unless FFD_NO_VSYNC is set. */
void gl1_set_vsync(int on);
/* Low latency (owner 12-12): with vsync, present with Mailbox when the surface offers it (else Fifo, as before); live. Vsync off is
 * unchanged (Immediate, else Mailbox, else Fifo). gl1_low_latency_available: -1 not known yet (no surface), 0 / 1. */
void gl1_set_low_latency(int on);
int gl1_low_latency_available(void);
/* 1 while presenting blocks at the display's rate (Fifo): a host that relies on vsync for pacing needs its own timer otherwise */
int gl1_present_paced(void);
void gl1_set_before_present(void (*fn)(void));  /* v0.5.0: called right before each Present (the host frame limiter holds it to an even time) */
/* Number of draws in the last finished frame (for logs/tests). */
int gl1_last_frame_draws(void);

/* --- image options and widescreen (docs/NOTES.md "Image options", "Widescreen"); defaults = the original look --- */
enum { GL1_FILTER_ORIGINAL, GL1_FILTER_SHARP, GL1_FILTER_NEAREST };  /* texture sampling of the game's art */
enum { GL1_POST_OFF, GL1_POST_CRT, GL1_POST_SHARP };                 /* final pass; SHARP = drawn at 640x384, sharp-bilinear up */
/* filter: GL1_FILTER_*; supersample: 1 or 2 (render target 2x the window, averaged down); post: GL1_POST_* */
void gl1_set_image_options(int filter, int supersample, int post);
int gl1_supersample(void);  /* 1 or 2: so many pixels of the picture are one of the window, each way */
/* Sprite upscaler (upscale.h): 0 off, 1 Scale2x, 2 Scale3x. Re-uploads the sprite textures at once. Off = byte-identical to before. */
void gl1_set_upscale(int mode);
/* From now on the game's draws use the GL viewport widened about its centre by factor (> 1), so a pass with its own
 * projection fills a wider part of the window; 0 or 1 = off. Host overlays are never widened. */
void gl1_set_wide(float factor);
/* Wide canvas (docs/decomp/WIDESCREEN.md): from now on the game's draws keep their mapping (virtual x 0..640 = the old
 * 4:3 box) but are clipped to the viewport widened by factor, so geometry at x < 0 or > 640 fills the margins. */
void gl1_set_canvas(float factor);
/* The y twins of gl1_set_wide / gl1_set_canvas (order B: windows narrower than 5:3, virtual y 0..384 = the box; the viewport
 * grows about its centre vertically). 0 or 1 = off. */
void gl1_set_wide_y(float factor);
void gl1_set_canvas_y(float factor);
/* F1 "Battle window size: Large" (owner 12-18): while on, the game's draws keep the game's own fit box (Fit's size) instead of
 * pixel scaling's whole-scale box; their extents are kept, and gl1_fitbox_hit tells whether a window point (pixels, top-left
 * origin) lies on one of them in the last frame (the host then hands that tap to the game unconverted). Off at every frame end. */
void gl1_set_fitbox(int on);
int gl1_get_fitbox(void);
void gl1_set_fitbox_scale(float f);  /* Large's margin: the fit box scaled by f (<= 1) about the window centre (wsaxis.h ws_large_f) */
int gl1_fitbox_hit(float x, float y);
/* scaling=pixel (settings.c): a whole-number scale k, the canvas = window / k in both axes (wsaxis.h ws_pixel_k; docs/PIXEL-PERFECT-PLAN.md) */
void gl1_set_pixel(int on);
int gl1_pixel_on(void);
int gl1_pixel_pending(void);  /* a Picture size change waits for the open field message to close */
void gl1_pixel_hold(void);    /* an engine drew a wide field message this frame */
int gl1_pixel_frame(void);    /* at each frame start: 1 = a waiting change applied now */
/* Text fit (src/runtime/textfit.c, ORCH/owner 12-13): while on, the textured triangle draws (one DrawString's glyph quads) are scaled by
 * sx, sy around an anchor taken from the first such draw's box: its left edge (halign 0), centre (1) or right edge (2), and its vertical
 * centre. Off again before anything else is drawn. */
/* a place of the game's drawing (its units, as gl1_host_quad's) in the picture's pixels; *unit = a unit's width there */
void gl1_place_px(float x, float y, float *px, float *py, float *unit);
void gl1_text_fit(float sx, float sy, int halign);
void gl1_text_fit_off(void);
void gl1_text_right(float w);  /* after gl1_text_fit(.., 0): a right-aligned string, w the width the game placed it by (game units): what is drawn ends exactly at its right edge */
void gl1_text_tint(float r, float g, float b);  /* after gl1_text_fit (or without one), until gl1_text_fit_off: that string's glyphs times this colour (M 12-26: light blue labels) */
void gl1_text_centre(int on);  /* the next string's glyph quads centred on its origin (its own drawn box; 0 = off) */
float gl1_text_centre_w(void);
void gl1_grey_capture(void);
void gl1_tint_map(int map);   /* TEST FFD_TINT_LOG: the field map being drawn */  /* the next draw (a dim fill over a waiting list) is not drawn: next frame, the text centred in its box is grey (min 0x80) */  /* the last centred string's drawn width in 640x384 units (its text projection: 384 lines), 0 = none */
void gl1_set_field_zoom(float z);  /* field zoom-out: 1 off, 1.25, 1.5 (docs/FIELD-ZOOM.md) */
float gl1_field_zoom(void);
float gl1_map_ppu(void);  /* screen pixels of one unit of the flat field map, as the last frame drew it; 0 = it drew none (battle, menu, the world map's 3D view) */
/* The mean colour (0xRRGGBBAA) of the opaque texels in the top 4 rows of GL texture `name` at its last upload, 0 if none (order B battle bg). */
uint32_t gl1_tex_top_avg(uint32_t name);
/* The window (drawable) size in pixels. */
void gl1_window_size(int *w, int *h);
/* Drop the game's draws from now until the frame ends (the pillar art beside a widescreen picture). */
void gl1_drop_game_draws(int on);
/* The game's textured quads read only their own part of the texture, up to its last dots: enlarged, the empty dots beside it showed as a grey line. */
void gl1_own_edges(int on);
/* Forget everything recorded since the last end_frame without drawing it (extra render() calls of fast-forward). */
void gl1_discard_frame(void);

#ifdef __cplusplus
}
#endif
