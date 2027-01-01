/* Host UI canvas (name entry box, settings menu): an RGBA8 image drawn with gl1_overlay_rgba after the game's frame.
 * Colours are 0xAABBGGRR (bytes R, G, B, A in memory). Text uses the game's font rasteriser (font.c: Noto Sans, then
 * the Noto CJK fonts), so every language's script renders. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "dirty.h"

typedef struct {
    uint8_t *px;
    int w, h;
    size_t cap;
} ov_canvas;

void ov_begin(ov_canvas *c, int w, int h, uint32_t bg);              /* resize + fill */
/* W 12-21: a clip for the settings menu's partial redraws: ov_text, bluepage's shapes and the menu's skins write only inside x0 <= x < x1,
 * y0 <= y < y1 while on (each pixel's result depends only on that pixel, so a clipped redraw gives the full redraw's pixels there) */
typedef struct { int on, x0, y0, x1, y1; } ov_clip_t;  /* on = 2 (ov_pass): ov_begin, ov_fill and the button glyphs keep to it too */
extern ov_clip_t ov_clip;
extern int ov_over;  /* 1: texts and glyphs keep a see-through canvas right (straight alpha), so it can be laid over another picture later */
static inline int ov_clip_misses(int x0, int y0, int x1, int y1) { return ov_clip.on && (x1 <= ov_clip.x0 || y1 <= ov_clip.y0 || x0 >= ov_clip.x1 || y0 >= ov_clip.y1); }  /* a box wholly outside */
static inline int ov_clipped(int x, int y) { return ov_clip.on && (x < ov_clip.x0 || y < ov_clip.y0 || x >= ov_clip.x1 || y >= ov_clip.y1); }
/* A page that draws only what moved (dirty.h). Every frame:
 *     ov_note(&notes); draw(); n = ov_noted(&notes, &canvas); for (i = 0; i < n; i++) { ov_pass(&notes, i); draw(); } ov_clip.on = 0;
 * The first draw() only notes each shape and its box (ov_begin, ov_fill, ov_outline, ov_text, the button glyphs; the canvas is not touched). n = 0:
 * the canvas is as it has to be; else a pass for each box that changed (one without a clip for a new size, font or ground): ov_begin clears the box and
 * the rest is drawn in it, so the pixels are those of a whole redraw */
typedef struct { dirty_t d; dirty_box_t box[DIRTY_MAX]; int all; } ov_notes;
void ov_note(ov_notes *p);
int ov_noted(ov_notes *p, const ov_canvas *c);
void ov_pass(const ov_notes *p, int i);
void ov_fill(ov_canvas *c, int x, int y, int w, int h, uint32_t rgba);
void ov_outline(ov_canvas *c, int x, int y, int w, int h, int t, uint32_t rgba);
int ov_text(ov_canvas *c, int x, int y, float size, const char *s, uint32_t rgb);  /* returns the advance */
int ov_text_ink(float size, const char *s, int *x0, int *y0, int *x1, int *y1);  /* the drawn pixels' box from ov_text's origin */
int ov_text_width(float size, const char *s);
int ov_font_height(float size);
int ov_utf8_len(unsigned char c);

/* Controller button glyphs, drawn in code (no art files). `button` is an OVG_* value, `style` a CTRLUI_* value (runtime.h:
 * XBOX / PLAYSTATION / NINTENDO / KEYBOARD). ov_glyph draws one glyph h px tall with its top-left at x,y and returns its width
 * (circles h, capsules and keycaps wider); ov_glyph_width gives the same width without drawing. Readable at h = 20..48.
 * OVG_A..OVG_Y are the game's PB_A.. buttons: A = confirm = the SOUTH face button on every pad (Nintendo draws it as "B"). */
enum { OVG_A, OVG_B, OVG_X, OVG_Y, OVG_L, OVG_R, OVG_ZL, OVG_ZR, OVG_START, OVG_SELECT, OVG_DPAD, OVG_DPAD_UD, OVG_DPAD_LR, OVG_STICK_L, OVG_STICK_R,
       OVG_DPAD_L, OVG_DPAD_R,  /* one arm lit: the way to press now (target select's side switch). OVG_DPAD .. here on a keyboard: arrow keys */
       OVG_FULL,                /* the first start's full screen: F11 (the Mac: Alt+Enter), on a pad the button Y (Triangle) */
       OVG_STICK_R_UD,          /* the right stick, or its two keys, up and down */
       OVG_COUNT,
       OVG_P_MAP, OVG_P_SPRINT, OVG_P_MINIMAP, OVG_P_RANDOM, OVG_P_AUTO, OVG_P_NEXT, OVG_P_ALL,  /* the button or key of an action of one place (remap.h): ov_glyph, ov_glyph_width only */
       OVG_PAD0 = 100 };  /* + an SDL gamepad button without a sign (the back buttons): its short name in a pill */
int ov_glyph(ov_canvas *c, int x, int y, int h, int style, int button);
int ov_glyph_raw(ov_canvas *c, int x, int y, int h, int style, int button);  /* the physical button itself (no remap; the remap page) */
int ov_glyph_width(int h, int style, int button);
