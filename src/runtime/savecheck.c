/* See savecheck.h. */
#include "savecheck.h"

#define SLOT0 0x80
#define SLOT_SIZE 0x3b5c
#define CHAPTER 0x13       /* 0 .. 12, 14, 15 */
#define WORLD 0x20         /* which of the three sets of items: Light, Dark, both */
#define ITEMS 0x2a1        /* + set * 0x780: 640 item numbers, 16 bit */
#define PARTY_NOW 0x16a1
#define PARTY 0x16a2       /* three parties of eight heroes, 0xff = nobody */
#define HERO 0x1761        /* 24 records of 0xd1 bytes: length of the name, the name, .. +0x30 the job */
#define HERO_SIZE 0xd1
#define HEROES 24
#define NAME_MAX 47
#define JOBS 33            /* with the guests' own ones */
/* the Quick Save only, behind the save: where everybody stood (SAVES.md 3). 64 figures of 64 bytes each, then their 64 lists of steps (32 bytes each), then the
 * figure the camera follows */
#define FIGURES 64
#define FIGURE_SIZE 64
#define FIGURE_STEPS 26    /* which list of steps is this figure's */
#define STEPS_SIZE 32

const uint8_t *save_slot(const uint8_t *file, int n) { return file + SLOT0 + n * SLOT_SIZE; }
int save_slot_whole(const uint8_t *s) {
    unsigned sum = 0;
    if (s[0] != 3) return 0;
    for (int i = 0; i < SLOT_SIZE - 1; i++) sum += s[i];
    return (sum & 0xff) == s[SLOT_SIZE - 1];
}
static int name_ok(const uint8_t *r) {  /* real letters (UTF-8), none cut off */
    const int n = r[0];
    if (n > NAME_MAX) return 0;
    for (int i = 1; i <= n;) {
        const uint8_t b = r[i];
        const int k = b < 0x20 ? 0 : b < 0x80 ? 1 : b < 0xc2 ? 0 : b < 0xe0 ? 2 : b < 0xf0 ? 3 : b < 0xf5 ? 4 : 0;
        if (!k || i + k - 1 > n) return 0;
        for (int q = 1; q < k; q++) if ((r[i + q] & 0xc0) != 0x80) return 0;
        i += k;
    }
    return 1;
}
const char *save_slot_wrong(const uint8_t *s, int how) {
    const int c = s[CHAPTER], now = s[PARTY_NOW];
    if (c > 15 || c == 13) return "no such chapter";
    if (now > 2) return "no such party";
    int there = 0;
    for (int i = 0; i < 8; i++) {
        const int h = s[PARTY + now * 8 + i];
        if (h == 0xff) continue;
        if (h >= HEROES) return "no such hero";
        there++;
    }
    if (!there) return "a party without a hero";
    if (how != SAVE_STRICT) return NULL;
    for (int i = 0; i < 24; i++) if (s[PARTY + i] >= HEROES && s[PARTY + i] != 0xff) return "no such hero in another party";
    if (s[WORLD] > 2) return "no such world";
    for (int w = 0; w < 3; w++) for (int i = 0; i < 640; i++) { const uint8_t *p = s + ITEMS + w * 0x780 + 2 * i; if ((p[0] << 8 | p[1]) >= 640) return "no such item"; }
    for (int h = 0; h < HEROES; h++) {
        const uint8_t *r = s + HERO + h * HERO_SIZE;
        if (!name_ok(r)) return "a name that is no text";
        if (r[0x30] >= JOBS) return "no such job";
    }
    return NULL;
}
const char *save_place_wrong(const uint8_t *s) {
    const uint8_t *p = s + SLOT_SIZE;
    for (int i = 0; i < FIGURES; i++) if (p[i * FIGURE_SIZE + FIGURE_STEPS] >= FIGURES) return "no such list of steps";
    if (p[FIGURES * (FIGURE_SIZE + STEPS_SIZE)] >= FIGURES) return "the camera follows nobody";
    return NULL;
}
int save_file_ok(const uint8_t *file, size_t n, const char **why) {
    const char *w = NULL;
    int whole = 0;
    for (int i = 0; n == SAVE_FILE_SIZE && i < SAVE_SLOTS && !w; i++) {
        const uint8_t *s = save_slot(file, i);
        if (!save_slot_whole(s)) continue;
        whole++;
        w = save_slot_wrong(s, SAVE_STRICT);
    }
    if (!w && !whole) w = n == SAVE_FILE_SIZE ? "no whole slot" : "not the size of a save";
    if (why) *why = w;
    return !w;
}
