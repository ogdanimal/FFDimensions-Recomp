/* Cutting text into letters, for both engines (HOST_REPLACE of GetUTF8Size 0x37baf0 / GetUTF8Char 0x37bb6c; 1.1.3 0x79b18 / 0x79b70). The same answers as
 * the game's own for its texts; what is no letter is drawn as "?". tools/win/textsafe-test.c */
#pragma once
#include <stdint.h>

int utf8_size(const uint8_t *s);        /* bytes of the letter at s, 1 .. 4; NULL = -1 */
uint32_t utf8_char(const uint8_t *s);   /* its bytes as the game keeps them (the first one lowest); NULL = -1 */
