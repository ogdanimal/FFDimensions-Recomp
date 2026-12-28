/* Two fingers that go apart or together (the map page). No SDL: tools/win/twofinger-test.c runs the same code */
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

typedef struct { struct { uint64_t id; float x, y; int down; } f[2]; float first; } tf_t;
static inline void tf_clear(tf_t *t) { memset(t, 0, sizeof *t); }
/* action: 0 down, 1 move, 2 up or cancelled. known: how many fingers are on the screen now, this one too. on: the page is open.
 * 1 = two are down: how much farther apart than at first, and the middle between them */
static inline int tf_event(tf_t *t, int action, uint64_t id, float x, float y, int known, int on, float *grown, float *mx, float *my) {
    if (action == 0 && known <= 1) tf_clear(t);  /* it is alone: what is still noted here was let go without a word */
    int k = t->f[0].down && t->f[0].id == id ? 0 : t->f[1].down && t->f[1].id == id ? 1 : -1;
    if (action == 0 && k < 0) k = !t->f[0].down ? 0 : !t->f[1].down ? 1 : -1;
    if (k < 0) return 0;
    t->f[k].id = id; t->f[k].x = x; t->f[k].y = y; t->f[k].down = action != 2;
    if (!t->f[0].down || !t->f[1].down || !on) { t->first = 0; return 0; }
    const float d = fmaxf(hypotf(t->f[0].x - t->f[1].x, t->f[0].y - t->f[1].y), 20);
    if (t->first <= 0) t->first = d;
    *grown = d / t->first; *mx = (t->f[0].x + t->f[1].x) / 2; *my = (t->f[0].y + t->f[1].y) / 2;
    return 1;
}
