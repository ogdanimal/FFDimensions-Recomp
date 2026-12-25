/* The hand and the arrows of the i-mode menu styles, from the player's imported art (custom/styles/<thin|thick>/sysimg0_0.png), for our own pages
 * (bluepage.c bp_hand, bp_arrow_art). Main thread. */
#pragma once
#include <stdint.h>
enum { SA_HAND, SA_LEFT, SA_RIGHT, SA_DOWN, SA_N };
typedef struct { int w, h; const uint8_t *px; } style_pic_t;  /* RGBA, one entry for each of the art's own pixels */
/* NULL: the smooth one is right (style Original, Pixel Mode off, nothing imported, or a sheet with another kind of picture there) */
const style_pic_t *style_art(int what);
unsigned style_art_key(void);  /* another number = style_art may give other pictures */
