/* talktype.h: the text of talks letter by letter (Settings > Interface > Dialog windows > Text, settings.ini message_text). The game lays a page out as always and
 * waits for a key; only the letters drawn are counted here, by the game's own clock: the same speed at 30, 60 or 240 pictures a second, and fast forward
 * goes along. The method (the page stays the game's, a press shows the rest first) is Jorsall1's (THIRD-PARTY.txt), its first form for 1.1.3 came with
 * pull request 33. Both engines (enhance.c, enhance113.c) and the settings' example use this. Unit test: tools/ci/talktype-test.c.
 * Plain C, header only, no state of its own. */
#ifndef FFD_TALKTYPE_H
#define FFD_TALKTYPE_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { TT_INSTANT, TT_SLOW, TT_NORMAL, TT_FAST, TT_SPEEDS };
static inline int tt_rate(int speed) { return speed == TT_SLOW ? 15 : speed == TT_NORMAL ? 30 : speed == TT_FAST ? 60 : 0; }  /* letters a second, 0 = the whole page */

typedef struct {
    int serial, page;  /* the message (counted by the caller) and its page */
    int total, done;   /* the page's letters; all of them are out */
    int up;            /* no key was down for a moment since the page began: the press that opened it is over */
    double out;        /* the letters that are out */
    int64_t last;      /* the clock (ns) when this was looked at last */
} talktype_t;

#define TT_LEAP 150000000ll  /* a longer pause (the settings, a loading map) counts as this much */
#define TT_GAP 1000000000ll  /* not looked at for so long: a page that is there now has been read already */

/* a page stands on the screen, waiting for a key. serial 0 = the caller has seen no message begin */
static inline void tt_see(talktype_t *t, int serial, int page, int total, int rate, int64_t now) {
    if (serial != t->serial || page != t->page) {
        const int fresh = serial != t->serial || (now >= t->last && now - t->last < TT_GAP);
        t->serial = serial; t->page = page; t->out = 0; t->up = 0; t->done = !fresh; t->last = now;
    }
    int64_t d = now - t->last;
    t->last = now;
    t->total = total;
    if (rate <= 0) t->done = 1;
    if (t->done) return;
    if (d < 0) d = 0;
    if (d > TT_LEAP) d = TT_LEAP;
    t->out += (double)d * rate / 1e9;
    if (t->out >= total) t->done = 1;
}
static inline void tt_idle(talktype_t *t, int64_t now) { t->last = now; }  /* the message is there, no page waits (it scrolls to the next one) */
static inline void tt_whole(talktype_t *t, int page) { t->page = page; t->done = 1; }  /* wrapped again while it is open: nothing is typed twice */
static inline int tt_left(const talktype_t *t) { return t->done ? -1 : (int)t->out; }  /* the letters to draw, -1 = all */
/* is a key down? 1 = this press shows the rest of the page (and does no more) */
static inline int tt_press(talktype_t *t, int down) {
    if (!down) { t->up = 1; return 0; }
    if (!t->up || t->done) return 0;
    t->done = 1;
    return 1;
}
/* UTF-8: whole letters, never bytes */
static inline int tt_letters(const char *s) { int n = 0; for (; s && *s; s++) n += ((unsigned char)*s & 0xc0) != 0x80; return n; }
/* the first n letters of s into out; 0 = s is no longer than that (out is not used) */
static inline int tt_cut(const char *s, int n, char *out, size_t cap) {
    size_t i = 0;
    for (; s[i]; i++) if (((unsigned char)s[i] & 0xc0) != 0x80 && n-- <= 0) break;
    if (!s[i]) return 0;
    if (i > cap - 1) for (i = cap - 1; i && ((unsigned char)s[i] & 0xc0) == 0x80;) i--;
    memcpy(out, s, i);
    out[i] = 0;
    return 1;
}
#endif
