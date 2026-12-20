/* Text rasteriser behind the Java drawFont / getFontHeight callbacks (font.c). */
#pragma once
#include <stdint.h>

/* Game language as getLanguage reports it (0 ja, 1 en, 2 fr, 6 zh-Hans, 7 zh-Hant, 8 ko);
 * picks the CJK fallback font. Set before the first drawFont. */
extern int font_language;
void font_forget(void);  /* drops the loaded fonts: the next text loads them again, in the order of font_language at that time (firstrun.c) */
/* getFontHeight(textSize) */
int font_height(float size);
/* drawFont(ch, cell, textSize, 0): fills out[0] = advance, out[1] = h, then h*h ARGB ints.
 * Returns h (the array needs h*h + 2 ints; call font_height first, h may be clamped to cell). */
int font_draw(const char *utf8, int len, float size, int cell, int32_t *out, int out_n);
extern int font_custom_on;
extern int font_custom_started;  /* font_custom_on when the game's first text latched it; -1 = not yet */  /* settings: font = custom (latched at the first text) */
/* the game's text (drawFont): the player's own font first when FFD_FONT_FILE is set at start (Settings > Game > Font: Custom), else font_draw */
int font_draw_game(const char *utf8, int len, float size, int cell, int32_t *out, int out_n);
/* a font file's name (ASCII part of its full name) and how many characters it has; 0 = a font stb_truetype reads */
#include <stddef.h>
int font_probe(const char *path, char *family, size_t n, int *nchars);
