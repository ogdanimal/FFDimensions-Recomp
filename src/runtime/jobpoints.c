/* jobpoints.h: the rules */
#include "jobpoints.h"
#include <string.h>

static int raisable(int job) { return job >= JP_FIRST && job <= JP_LAST; }
static int least(int a, int b) { return a < b ? a : b; }
static int most(int a, int b) { return a > b ? a : b; }

int jp_free(const jp_hero *h) { return h->reach[0] <= JP_TOP ? h->reach[0] : JP_FREE; }
int jp_open_points(const jp_hero *h, int job) { return most(0, h->reach[job] - most(h->level[job], jp_free(h))); }

/* the level a job has now: what it was, as far as it can still reach it. AP of a level that is gone is gone, too */
static void settle(jp_edit *e, int job) {
    const int kept = e->now.reach[job] >= e->was.level[job];
    e->now.level[job] = kept ? e->was.level[job] : e->now.reach[job];
    e->now.ap[job] = kept ? e->was.ap[job] : 0;
}

void jp_open(jp_edit *e, const jp_hero *h, uint32_t jobs, const uint8_t *top, int all, int costs) {
    memset(e, 0, sizeof *e);
    e->was = e->now = *h;
    for (int j = JP_FIRST; j <= JP_LAST; j++) e->jobs |= jobs & 1u << j;
    for (int j = 0; j < JP_JOBS; j++) e->top[j] = top ? (uint8_t)least(top[j], JP_TOP) : JP_TOP;
    e->all = all;
    e->costs = costs;
}

/* owner 12-31: while a step is free, points stay as they are, up and down, by whatever button. (The save doesn't say which levels were paid for: a level raised for
 * nothing gave a point when it was taken back.) */
int jp_right(jp_edit *e, int job) {
    if (!raisable(job) || e->now.reach[job] >= e->top[job]) return JP_AT_TOP;
    const int pay = e->costs && e->now.reach[job] >= jp_free(&e->now);  /* (below its free levels, lowered while that was free: back up for nothing, no point could come back) */
    if (pay && e->now.points < 1) return JP_NO_POINTS;
    e->now.reach[job]++;
    if (pay) e->now.points--;
    settle(e, job);
    return JP_OK;
}
int jp_left(jp_edit *e, int job) {
    if (!raisable(job) || e->now.reach[job] <= (e->costs ? jp_free(&e->now) : 0)) return JP_AT_BOTTOM;
    if (e->costs && !e->all && e->now.reach[job] <= e->now.level[job]) return JP_REACHED;
    if (e->costs && e->now.points >= JP_MOST) return JP_FULL;
    e->now.reach[job]--;
    if (e->costs) e->now.points++;
    settle(e, job);
    return JP_OK;
}

/* down to its free levels, or only to the level it has */
static int take(jp_edit *e, int job, int all) {
    if (!raisable(job)) return 0;
    const int down = all ? jp_free(&e->now) : most(jp_free(&e->now), e->now.level[job]);
    const int less = most(0, e->now.reach[job] - down), n = e->costs ? least(less, JP_MOST - e->now.points) : less;
    if (n <= 0) return 0;
    e->now.reach[job] = (uint8_t)(e->now.reach[job] - n);
    if (e->costs) e->now.points += n;
    settle(e, job);
    return n;
}
int jp_take_job(jp_edit *e, int job) {
    return take(e, job, e->all);
}
/* every job that has points, also one the page doesn't show (the other side's): else they would be stuck there */
int jp_take_all(jp_edit *e) {
    int n = 0;
    for (int j = JP_FIRST; j <= JP_LAST; j++) n += take(e, j, e->all);
    return n;
}
int jp_drops(const jp_edit *e, int job) { return e->now.level[job] < e->was.level[job]; }

int jp_set_free(jp_edit *e, int n) {
    const int old = jp_free(&e->now);
    int back = 0;
    uint8_t to[JP_JOBS];
    n = most(0, least(n, JP_TOP));
    for (int j = JP_FIRST; j <= JP_LAST; j++) {
        const int paid = most(0, e->now.reach[j] - old), r = least(n + paid, e->top[j]);
        to[j] = (uint8_t)r;
        back += paid - most(0, r - n);
    }
    if (!e->costs) back = 0;
    if (e->now.points + back > JP_MOST) return JP_FULL;
    e->now.points += back;
    e->now.reach[0] = (uint8_t)n;
    for (int j = JP_FIRST; j <= JP_LAST; j++) { e->now.reach[j] = to[j]; settle(e, j); }
    return JP_OK;
}
int jp_extra(jp_edit *e, int n) {
    const int before = e->now.points;
    e->now.points = most(0, least(before + most(-JP_MOST, least(n, JP_MOST)), JP_MOST));
    return e->now.points - before;
}
void jp_undo(jp_edit *e) { e->now = e->was; }
int jp_job_changed(const jp_edit *e, int job) { return e->now.reach[job] != e->was.reach[job] || e->now.level[job] != e->was.level[job]; }
int jp_changed(const jp_edit *e) {
    if (e->now.points != e->was.points || e->now.reach[0] != e->was.reach[0]) return 1;
    for (int j = JP_FIRST; j <= JP_LAST; j++) if (jp_job_changed(e, j)) return 1;
    return 0;
}

/* ---- the story */
static uint32_t below(uint64_t *x, uint32_t n) {  /* splitmix64, 0 .. n - 1 (as fourjob.c) */
    uint64_t z = *x += 0x9e3779b97f4a7c15ull;
    z = (z ^ z >> 30) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ z >> 27) * 0x94d049bb133111ebull;
    z ^= z >> 31;
    return (uint32_t)((z >> 32) * n >> 32);
}
#define STREAM(kind, side) ((uint64_t)(0x40u + (kind) * 4u + (side)) << 40)  /* apart from the draws of fourjob.c (1 .. 3 << 40) */

/* the same total in new portions: some gifts are heavy, some light, none is empty */
static int portion(uint64_t seed, int side, const jp_gifts *g, int gift) {
    uint64_t x = seed ^ STREAM(0, side);
    int weight[JP_GIFTS], got[JP_GIFTS], total = 0;
    for (int i = 0; i < g->n; i++) { weight[i] = (int)below(&x, 9); total += g->amount[i]; got[i] = 1; }
    if (total > g->n * JP_PORTION || total < g->n) return g->amount[gift];
    for (total -= g->n; total > 0; total--) {
        int sum = 0, some = 0;
        for (int i = 0; i < g->n; i++) if (got[i] < JP_PORTION) sum += weight[i];
        if (!sum) { some = 1; for (int i = 0; i < g->n; i++) if (got[i] < JP_PORTION) sum++; }  /* only light ones are left: each alike */
        int at = (int)below(&x, (uint32_t)sum), i = 0;
        for (; i < g->n; i++) {
            if (got[i] >= JP_PORTION) continue;
            const int w = some ? 1 : weight[i];
            if (at < w) break;
            at -= w;
        }
        if (i < g->n) got[i]++;
    }
    return got[gift];
}

int jp_story(int mode, uint64_t seed, int side, const jp_gifts *g, int gift, int amount) {
    static const uint8_t times[JP_STORY_COUNT] = {[JP_STORY_STANDARD] = 1, [JP_STORY_2X] = 2, [JP_STORY_3X] = 3, [JP_STORY_4X] = 4, [JP_STORY_6X] = 6, [JP_STORY_8X] = 8,
                                                  [JP_STORY_12X] = 12, [JP_STORY_16X] = 16};
    if (amount <= 0 || mode < 0 || mode >= JP_STORY_COUNT) return amount;
    const int listed = g && gift >= 0 && gift < g->n && g->n <= JP_GIFTS;
    if (times[mode]) return least(amount * times[mode], JP_MOST);
    if (mode == JP_STORY_NONE) return 0;
    if (mode == JP_STORY_HALF) {
        if (!listed) return (amount + 1) / 2;
        int before = 0;  /* rounded over the whole story, not gift by gift */
        for (int i = 0; i < gift; i++) before += g->amount[i];
        return (before + g->amount[gift] + 1) / 2 - (before + 1) / 2;
    }
    if (!listed) return amount;
    if (mode == JP_STORY_SHUFFLED) return portion(seed, side, g, gift);
    uint64_t x = (seed ^ STREAM(1, side)) + (uint64_t)gift * 0x632be59bd9b4e019ull;
    return most(1, (int)below(&x, (uint32_t)(2 * amount + 1)));  /* a surprise, but never none */
}
