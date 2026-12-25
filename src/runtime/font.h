/* Text rasteriser behind the Java drawFont / getFontHeight callbacks (font.c). */
#pragma once
#include <stdint.h>

/* Game language as getLanguage reports it (0 ja, 1 en, 2 fr, 6 zh-Hans, 7 zh-Hant, 8 ko);
 * picks the CJK fallback font. Set before the first drawFont. */
extern int font_language;
void font_forget(void);  /* drops the loaded fonts: the next text loads them again, in the order of font_language at that time (firstrun.c) */
/* getFontHeight(textSize) */
int font_height(float size);
int font_rise(float size);  /* the settings menu, in the player's font: rows font_draw's cell has on top of font_height, for letters taller than the text size; else 0 */
/* drawFont(ch, cell, textSize, 0): fills out[0] = advance, out[1] = h, then h*h ARGB ints.
 * Returns h (the array needs h*h + 2 ints; call font_height first, h may be clamped to cell). */
int font_advance(const char *utf8, int len, float size);  /* font_draw's out[0] (the settings menu text), no rasterising */
int font_has(const char *utf8, int len);  /* 0 = no font has this character: it would be an empty box */
int font_draw(const char *utf8, int len, float size, int cell, int32_t *out, int out_n);
extern int font_custom_on;
extern int font_reset_want;
int font_menu_custom(void);  /* the settings menu draws now, in the player's font */
extern int font_gen;   /* +1 when the custom font changes */
extern int font_menu;  /* the settings menu draws: its text in the custom font too (Font = Custom) */               /* the engine empties the game's glyph cache (MtxFont::InitGlyphData) before its next frame */
int font_guard_frame(void);  /* every frame: the start guard of the player's font (font.c); 1 = set Font back to Game and save */
extern int font_guard_note;  /* 1 = the last start ended with that font, 2 = the font cannot be read; the host shows one line and sets it to 0 */
void font_custom_set(int on, int force);  /* live: the setting, or force = a new font file */
extern int font_custom_started;  /* font_custom_on when the game's first text latched it; -1 = not yet */  /* settings: font = custom (latched at the first text) */
/* the game's text (drawFont): the player's own font first when FFD_FONT_FILE is set at start (Settings > Game > Font: Custom), else font_draw */
int font_draw_game(const char *utf8, int len, float size, int cell, int32_t *out, int out_n);
/* a font file's name (ASCII part of its full name) and how many characters it has; 0 = a font stb_truetype reads */
#include <stddef.h>
int font_probe(const char *path, char *family, size_t n, int *nchars);
