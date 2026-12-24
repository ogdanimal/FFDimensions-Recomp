/* See textsafe.h. */
#include "textsafe.h"

int utf8_size(const uint8_t *s) {
    if (!s) return -1;
    const int n = s[0] < 0x80 ? 1 : s[0] < 0xc2 ? 1 : s[0] < 0xe0 ? 2 : s[0] < 0xf0 ? 3 : s[0] < 0xf8 ? 4 : 1;
    for (int i = 1; i < n; i++) if ((s[i] & 0xc0) != 0x80) return 1;  /* cut off (the end of the text too) */
    return n;
}
uint32_t utf8_char(const uint8_t *s) {
    const int n = utf8_size(s);
    if (n < 0) return ~0u;
    if (n == 1) return s[0] < 0x80 ? s[0] : '?';
    uint32_t v = 0;
    for (int i = 0; i < n; i++) v |= (uint32_t)s[i] << 8 * i;
    return v;
}
