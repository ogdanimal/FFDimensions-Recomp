/* Host UI canvas (name entry box, settings menu): an RGBA8 image drawn with gl1_overlay_rgba after the game's frame.
 * Colours are 0xAABBGGRR (bytes R, G, B, A in memory). Text uses the game's font rasteriser (font.c: Noto Sans, then
 * the Noto CJK fonts), so every language's script renders. */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t *px;
    int w, h;
    size_t cap;
} ov_canvas;

void ov_begin(ov_canvas *c, int w, int h, uint32_t bg);              /* resize + fill */
void ov_fill(ov_canvas *c, int x, int y, int w, int h, uint32_t rgba);
void ov_outline(ov_canvas *c, int x, int y, int w, int h, int t, uint32_t rgba);
int ov_text(ov_canvas *c, int x, int y, float size, const char *s, uint32_t rgb);  /* returns the advance */
int ov_text_width(float size, const char *s);
int ov_font_height(float size);
int ov_utf8_len(unsigned char c);

/* Controller button glyphs, drawn in code (no art files). `button` is an OVG_* value, `style` a CTRLUI_* value (runtime.h:
 * XBOX / PLAYSTATION / NINTENDO / KEYBOARD). ov_glyph draws one glyph h px tall with its top-left at x,y and returns its width
 * (circles h, capsules and keycaps wider); ov_glyph_width gives the same width without drawing. Readable at h = 20..48.
 * OVG_A..OVG_Y are the game's PB_A.. buttons: A = confirm = the SOUTH face button on every pad (Nintendo draws it as "B"). */
enum { OVG_A, OVG_B, OVG_X, OVG_Y, OVG_L, OVG_R, OVG_ZL, OVG_ZR, OVG_START, OVG_SELECT, OVG_DPAD, OVG_DPAD_UD, OVG_DPAD_LR, OVG_STICK_L, OVG_STICK_R,
       OVG_DPAD_L, OVG_DPAD_R,  /* one arm lit: the way to press now (target select's side switch); keyboard: an arrow keycap */
       OVG_COUNT };
int ov_glyph(ov_canvas *c, int x, int y, int h, int style, int button);
int ov_glyph_raw(ov_canvas *c, int x, int y, int h, int style, int button);  /* the physical button itself (no remap; the remap page) */
int ov_glyph_width(int h, int style, int button);
