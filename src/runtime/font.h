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
