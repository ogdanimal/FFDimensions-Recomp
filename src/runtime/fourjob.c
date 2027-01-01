/* fourjob.h: Dimensional Job Fiesta's draw, run code, check and job mask. */
#include "fourjob.h"
#include <stdio.h>
#include <string.h>

static const char k_a32[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";  /* Crockford: no I L O U */
static const uint8_t k_own[2][5] = {{9, 11, 13, 15, 17}, {10, 12, 14, 16, 18}};  /* given in Chapters 1-4 and the final part */

static uint64_t fnv(uint64_t h, const void *p, size_t n) {
    const uint8_t *b = p;
    while (n--) h = (h ^ *b++) * 0x100000001b3ull;
    return h;
}
#define FNV0 0xcbf29ce484222325ull

void fj_defaults(fj_settings_t *s) {
    memset(s, 0, sizeof *s);
#define X(bits, name, std, max) s->name = std;
    FJ_JOB_FIELDS(X) FJ_RULE_FIELDS(X) FJ_WORLD_FIELDS(X) FJ_FOE_FIELDS(X) FJ_SAVE_FIELDS(X)
#undef X
    memset(s->top, JP_TOP, sizeof s->top);
}
static int job_part(const fj_settings_t *s) {  /* 1 = something is not standard */
#define X(bits, name, std, max) || s->name != std
    return 0 FJ_JOB_FIELDS(X);
}
static int rule_part(const fj_settings_t *s) { return 0 FJ_RULE_FIELDS(X); }
static int world_part(const fj_settings_t *s) { return 0 FJ_WORLD_FIELDS(X); }
static int foe_part(const fj_settings_t *s) { return 0 FJ_FOE_FIELDS(X); }
int fj_limits(const fj_settings_t *s) { return 0 FJ_SAVE_FIELDS(X); }  /* in the code it goes with the enemies' part */
#undef X
int fj_same(const fj_settings_t *a, const fj_settings_t *b) {
#define X(bits, name, std, max) && a->name == b->name
    return a->seed == b->seed && !memcmp(a->top, b->top, sizeof a->top) FJ_JOB_FIELDS(X) FJ_RULE_FIELDS(X) FJ_WORLD_FIELDS(X) FJ_FOE_FIELDS(X) FJ_SAVE_FIELDS(X);
#undef X
}
/* the randomizer options this version plays */
#define FJ_BUILT(X) X(2, chests, 0, 1) X(2, collect, 0, 1) X(2, boxes, 0, 2) X(2, shops, 0, 2) X(2, spells, 0, 2) X(2, prices, 0, 2) X(2, order, 0, 1) X(2, abils, 0, 2) X(2, growth, 0, 2) X(2, gear, 0, 2) \
    X(2, foes, 0, 2) X(2, hardstart, 0, 1) X(2, bosses, 0, 3) X(2, drops, 0, 1) X(2, steals, 0, 1)
#define FJ_LIMITS_BUILT 1  /* both engines count the saves (12-24); 0: such a code "needs a newer version" */
int fj_ready(const fj_settings_t *s) {
    fj_settings_t t;
    fj_shuffle(s, &t);
#define X(bits, name, std, max) t.name = 0;
    FJ_BUILT(X)
#undef X
    return !world_part(&t) && !foe_part(&t) && (FJ_LIMITS_BUILT || !fj_limits(&t));
}
int fj_shuffles(const fj_settings_t *s) {  /* (an option that counts for nothing here shuffles nothing) */
    fj_settings_t t = *s;
    fj_normal(&t);
    return world_part(&t) || foe_part(&t);
}
void fj_shuffle(const fj_settings_t *in, fj_settings_t *t) {
    *t = *in;
    fj_normal(t);
    const uint32_t p = t->preset;
    if (!p) return;
    t->preset = 0;  /* never change a line here without a new randver: codes that are out there keep their meaning */
    t->chests = t->shops = t->spells = 1;
    if (p >= 2) t->collect = t->boxes = 1;
    if (p >= 2) t->prices = t->abils = t->growth = t->foes = t->drops = t->steals = 1;
    if (p >= 3) { t->boxes = t->prices = t->abils = t->growth = t->gear = t->foes = 2; t->bosses = 3; t->order = t->hardstart = 1; }  /* (the order: only without a job draw, fj_normal) */
    fj_normal(t);
}
static int in_range(const fj_settings_t *s) {
    for (int i = 0; i < (int)sizeof s->top; i++) if (s->top[i] > JP_TOP) return 0;
#define X(bits, name, std, max) && s->name <= (max)
    return !(s->seed >> 40) && fj_droprate(s) <= 12 && (s->nodraw == FJ_OWN_CHOICE ? s->jobs != 0 : s->jobs == FJ_ALL_JOBS || s->jobs == FJ_CLASSIC || s->jobs == FJ_MAGIC || s->jobs == FJ_NO_MAGIC)
        FJ_JOB_FIELDS(X) FJ_RULE_FIELDS(X) FJ_WORLD_FIELDS(X) FJ_FOE_FIELDS(X) FJ_SAVE_FIELDS(X);
#undef X
}
int fj_has_draw(const fj_settings_t *s) { return !s->nodraw && s->njobs; }
int fj_needs_seed(const fj_settings_t *s) {
    return fj_has_draw(s) || world_part(s) || foe_part(s) || s->tops == FJ_TOPS_SHUFFLED || s->story == JP_STORY_SHUFFLED || s->story == JP_STORY_RANDOM;
}
void fj_normal(fj_settings_t *s) {
    if (s->nodraw == FJ_OWN_CHOICE && s->jobs == FJ_ALL_JOBS) s->nodraw = FJ_ANY_JOB;
    if (s->saves < 2) s->savesper = 0;                                  /* only a number of saves is counted */
    if (!s->saves) s->chapsave = 0;
    if (!s->saves && !s->quicksave) s->gameover = 0;                    /* (restore stands alone) */
    if (s->foes != 2) s->hardstart = 0;                                 /* only where the random encounters are wild */
    if (s->preset) {  /* a preset: nothing else of the randomizer counts */
        const uint32_t p = s->preset, v = s->randver, f = s->foever;
#define X(bits, name, std, max) s->name = std;
        FJ_WORLD_FIELDS(X) FJ_FOE_FIELDS(X)
#undef X
        s->preset = p; s->randver = v; s->foever = f;
    }
    if (!s->chests) { s->collect = 0; if (s->boxes == 2) s->boxes = 1; }  /* they trade places with what the chests hold */
    if (!s->nodraw) s->order = 0;                                       /* the code gives the jobs */
    if (!s->nodraw && !s->njobs) s->abils = s->growth = s->gear = s->tops = s->story = s->movejp = s->extrajp = 0;    /* nobody gets one */
    if (s->tops == FJ_TOPS_OWN) {  /* 20 for all of them is the standard */
        int low = 0;
        for (int i = 0; i < (int)sizeof s->top; i++) low |= s->top[i] != JP_TOP;
        if (!low) s->tops = FJ_TOPS_STANDARD;
    }
    if (s->tops != FJ_TOPS_OWN) memset(s->top, JP_TOP, sizeof s->top);
    if (!fj_has_draw(s)) {
        if (s->nodraw != FJ_OWN_CHOICE) { s->jobs = FJ_ALL_JOBS; s->freelancer = 0; s->rule = FJ_RULE_ANY; }
        if (s->nodraw) s->njobs = 4; else s->cross = 0;
        s->shared = s->late = s->reveal = s->dup = s->forbidden = s->last = s->split = 0;
        if (s->rule != FJ_RULE_ALL_USED) s->rule = FJ_RULE_ANY;
        if (!fj_needs_seed(s)) s->seed = 0;  /* nothing uses it */
    }
    if ((s->njobs > 4 && (s->rule == FJ_RULE_ALL_USED || s->rule == FJ_RULE_FIXED)) || (s->njobs < 4 && s->rule == FJ_RULE_FIXED)) s->rule = FJ_RULE_ANY;
    if (s->njobs == 1 || s->rule == FJ_RULE_NEWEST) s->forbidden = 0;
    const int own = s->rule == FJ_RULE_FIXED || s->rule == FJ_RULE_NEWEST;  /* they say themselves which job a hero takes */
    if (own || s->njobs < 3 || (s->shared && s->njobs < 6)) s->last = 0;  /* (one draw of five or fewer: nothing to leave out) */
    if (own || s->shared) s->split = 0;
}

/* the code as bits, highest first */
typedef struct { uint8_t b[40]; int at; } bits_t;
static void put_bits(bits_t *c, uint64_t v, int n) {
    while (n--) { if (v >> n & 1) c->b[c->at >> 3] |= (uint8_t)(0x80 >> (c->at & 7)); c->at++; }
}
static uint64_t get_bits(bits_t *c, int n) {
    uint64_t v = 0;
    while (n--) { v = v << 1 | (c->b[c->at >> 3] >> (7 - (c->at & 7)) & 1); c->at++; }
    return v;
}
static unsigned crc12(const bits_t *c, int n) {  /* polynomial 0x80f, start 0xfff, over the first n bits: finds every single wrong character */
    unsigned r = 0xfff;
    for (int i = 0; i < n; i++) {
        unsigned x = (c->b[i >> 3] >> (7 - (i & 7)) & 1) ^ r >> 11;
        r = (r << 1 & 0xfff) ^ (x ? 0x80f : 0);
    }
    return r;
}

/* the own top levels: one number of 75 bits, base 21, the job with the lowest id last; five bits 0 before it. As two halves of 40 bits: hi * 2^40 + lo */
static void put_tops(bits_t *c, const uint8_t top[17]) {
    uint64_t hi = 0, lo = 0;
    for (int i = 16; i >= 0; i--) { lo = lo * 21 + top[i]; hi = hi * 21 + (lo >> 40); lo &= 0xffffffffffull; }
    put_bits(c, hi, 40); put_bits(c, lo, 40);
}
static int get_tops(bits_t *c, uint8_t top[17]) {  /* 0 = the number is too big */
    uint64_t hi = get_bits(c, 40), lo = get_bits(c, 40);
    for (int i = 0; i < 17; i++) {
        lo |= hi % 21 << 40; hi /= 21;
        top[i] = (uint8_t)(lo % 21); lo /= 21;
    }
    return !hi && !lo;
}

int fj_encode(const fj_settings_t *in, char out[FJ_CODE_SIZE]) {
    fj_settings_t n = *in, *s = &n;
    out[0] = 0;
    fj_normal(s);
    if (!in_range(s)) return -1;
    bits_t c = {{0}, 0};
    int jp = job_part(s), rp = rule_part(s), wp = world_part(s), ep = foe_part(s) || fj_limits(s);
    put_bits(&c, s->tops == FJ_TOPS_OWN ? FJ_FORM_TOPS : FJ_FORM, 4);
    put_bits(&c, (uint64_t)(jp << 3 | rp << 2 | wp << 1 | ep), 4);
    put_bits(&c, s->seed, 40);
#define X(bits, name, std, max) put_bits(&c, s->name, bits);
    if (jp) { FJ_JOB_FIELDS(X) }
    if (rp) { FJ_RULE_FIELDS(X) }
    if (wp) { FJ_WORLD_FIELDS(X) }
    if (ep) { FJ_FOE_FIELDS(X) FJ_SAVE_FIELDS(X) }
#undef X
    if (s->tops == FJ_TOPS_OWN) put_tops(&c, s->top);
    put_bits(&c, crc12(&c, c.at), 12);
    int chars = c.at / 5;
    char *o = out;
    memcpy(o, "FFD", 3); o += 3;
    c.at = 0;
    for (int i = 0; i < chars; i++) {
        if (i % 4 == 0) *o++ = '-';
        *o++ = k_a32[get_bits(&c, 5)];
    }
    *o = 0;
    return 0;
}

int fj_decode(const char *code, fj_settings_t *out) {
    char t[FJ_CODE_CHARS + 3];
    int n = 0;
    for (; *code; code++) {
        char c = *code;
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z'))) continue;  /* dashes, spaces, line ends, anything outside ASCII */
        if (n == (int)sizeof t) return -1;
        t[n++] = c == 'O' ? '0' : c == 'I' || c == 'L' ? '1' : c;
    }
    const char *p = t;
    if (n >= 3 && !memcmp(t, "FFD", 3)) { p += 3; n -= 3; }  /* a code itself never starts with F (FJ_FORM) */
    if (n < 12 || n > FJ_CODE_CHARS || n % 8 != 4) return -1;  /* 48 bits + 40 for each part + 80 for own top levels + 12 */
    bits_t c = {{0}, 0};
    for (int i = 0; i < n; i++) {
        const char *q = memchr(k_a32, p[i], 32);
        if (!q) return -1;
        put_bits(&c, (uint64_t)(q - k_a32), 5);
    }
    c.at = 5 * n - 12;
    if (get_bits(&c, 12) != crc12(&c, 5 * n - 12)) return -1;
    c.at = 0;
    unsigned form = (unsigned)get_bits(&c, 4), f = (unsigned)get_bits(&c, 4);
    if (form != FJ_FORM && form != FJ_FORM_TOPS) return -2;
    if (n != 12 + 16 * (form == FJ_FORM_TOPS) + 8 * (int)(f >> 3) + 8 * (int)(f >> 2 & 1) + 8 * (int)(f >> 1 & 1) + 8 * (int)(f & 1)) return -1;
    fj_settings_t r, w;
    fj_defaults(&r);
    r.seed = get_bits(&c, 40);
#define X(bits, name, std, max) r.name = (uint32_t)get_bits(&c, bits);
    if (f & 8) { FJ_JOB_FIELDS(X) if (!job_part(&r)) return -2; }  /* one setup = one code: a part that is all standard is left out .. */
    if (f & 4) { FJ_RULE_FIELDS(X) if (!rule_part(&r)) return -2; }
    if (f & 2) { FJ_WORLD_FIELDS(X) if (!world_part(&r)) return -2; }
    if (f & 1) { FJ_FOE_FIELDS(X) FJ_SAVE_FIELDS(X) if (!foe_part(&r) && !fj_limits(&r)) return -2; }
#undef X
    if ((form == FJ_FORM_TOPS) != (r.tops == FJ_TOPS_OWN) || (form == FJ_FORM_TOPS && !get_tops(&c, r.top))) return -2;
    w = r;
    fj_normal(&w);  /* .. and so is an option another one switches off */
    if (!in_range(&r) || !fj_same(&w, &r) || fj_validate(&r)) return -2;
    *out = r;
    return 0;
}

int fj_given(int job) { return job <= 8 ? 1 : 2 + (job - 9) / 2; }

static uint32_t below(uint64_t *x, uint32_t n) {  /* splitmix64, 0 .. n - 1 */
    uint64_t z = *x += 0x9e3779b97f4a7c15ull;
    z = (z ^ z >> 30) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ z >> 27) * 0x94d049bb133111ebull;
    z ^= z >> 31;
    return (uint32_t)((z >> 32) * n >> 32);
}

/* jobs from both sides: the story gives the ids 9 .. 16 in this order, so at slot k every id up to the side's own job of that point is there; 17 and
 * 18 come in the final part in an order that is not proven, so neither side draws the other's */
static int there(int side, int k, int j) {
    static const uint8_t last[3][FJ_MAX] = {{8, 9, 11, 13, 15, 17}, {8, 10, 12, 14, 16, 18}, {8, 9, 11, 13, 15, 16}};
    return j <= last[side][k - 1] && !(side == FJ_DARK && j == 17);
}

static int draw_side(const fj_settings_t *s, int side, uint8_t *job, uint8_t *forbidden) {
    uint64_t x = s->seed | (uint64_t)(side + 1) << 40;
    uint32_t got = 0;
    for (int k = 1; k <= (int)s->njobs; k++) {
        uint8_t c[17];
        uint32_t n = 0;
        for (int j = 2; j <= 18; j++) {
            if (!s->cross && j > 8 && (side == FJ_SHARED || (j & 1) != (side == FJ_LIGHT))) continue;  /* 9, 11 .. 17 Light, 10, 12 .. 18 Dark */
            if (!(s->jobs >> (j - 2) & 1) || (!s->late && (s->cross ? !there(side, k, j) : fj_given(j) > k)) || (!s->dup && (got >> j & 1))) continue;
            c[n++] = (uint8_t)j;
        }
        if (!n) return -1;
        job[k - 1] = c[below(&x, n)];
        got |= 1u << job[k - 1];
    }
    const uint8_t no = s->forbidden ? job[below(&x, s->njobs)] : 0;
    *forbidden = got == 1u << no ? 0 : no;  /* never the side's only different job ("Same job twice") */
    return 0;
}

int fj_draw(const fj_settings_t *s, fj_draw_t *d) {
    memset(d, 0, sizeof *d);
    if (!in_range(s)) return -1;
    if (!fj_has_draw(s)) return 0;  /* n = 0 */
    d->n = (int)s->njobs;
    if (s->shared) {
        if (draw_side(s, FJ_SHARED, d->job[FJ_LIGHT], &d->forbidden[FJ_LIGHT])) return -1;
        memcpy(d->job[FJ_DARK], d->job[FJ_LIGHT], sizeof d->job[0]);
        d->forbidden[FJ_DARK] = d->forbidden[FJ_LIGHT];
        return 0;
    }
    return draw_side(s, FJ_LIGHT, d->job[FJ_LIGHT], &d->forbidden[FJ_LIGHT]) || draw_side(s, FJ_DARK, d->job[FJ_DARK], &d->forbidden[FJ_DARK]) ? -1 : 0;
}

const char *fj_validate(const fj_settings_t *s) {
    fj_draw_t d;
    if (s->nodraw == FJ_OWN_CHOICE && !s->jobs) return "Pick at least one job.";
    if (!in_range(s)) return "This setup is not valid.";
    if (fj_draw(s, &d)) return "The job set is too small for this many jobs.";
    return NULL;
}

static uint64_t fnv_num(uint64_t h, unsigned v) {  /* v (0 .. 99) in decimal */
    char t[2] = {(char)('0' + v / 10), (char)('0' + v % 10)};
    return v >= 10 ? fnv(h, t, 2) : fnv(h, t + 1, 1);
}
int fj_check(const fj_settings_t *s, char out[FJ_CHECK_SIZE]) {
    /* hashed text: the code, then for each stream of the draw "|side:job,job,..;forbidden" */
    char code[FJ_CODE_SIZE];
    fj_draw_t d;
    out[0] = 0;
    if (fj_encode(s, code) || fj_draw(s, &d)) return -1;
    uint64_t h = fnv(FNV0, code, strlen(code));
    for (int i = s->shared ? FJ_SHARED : FJ_LIGHT; fj_has_draw(s) && i <= (s->shared ? FJ_SHARED : FJ_DARK); i++) {
        int side = i == FJ_SHARED ? FJ_LIGHT : i;
        h = fnv(fnv_num(fnv(h, "|", 1), (unsigned)i), ":", 1);
        for (int k = 0; k < d.n; k++) { if (k) h = fnv(h, ",", 1); h = fnv_num(h, d.job[side][k]); }
        h = fnv_num(fnv(h, ";", 1), d.forbidden[side]);
    }
    fj_final_t f;  /* then "|x:job,job" the further jobs and "|r:job,job,job,job,job" the random five, when there are any */
    fj_final(s, &d, &f);
    if (f.n) h = fnv(h, "|x:", 3);
    for (int i = 0; i < f.n; i++) { if (i) h = fnv(h, ",", 1); h = fnv_num(h, f.extra[i]); }
    if (f.five) h = fnv(h, "|r:", 3);
    for (int j = 2, k = 0; f.five && j < 20; j++) if (f.five >> j & 1) { if (k++) h = fnv(h, ",", 1); h = fnv_num(h, (unsigned)j); }
    uint8_t top[JP_JOBS];
    if (s->tops == FJ_TOPS_SHUFFLED && fj_tops(s, &d, top)) {  /* and "|t:level,.." for the jobs 2 .. 18 */
        h = fnv(h, "|t:", 3);
        for (int j = JP_FIRST; j <= JP_LAST; j++) { if (j > JP_FIRST) h = fnv(h, ",", 1); h = fnv_num(h, top[j]); }
    }
    for (int i = 0; i < 6; i++) out[i] = k_a32[h >> (5 * (5 - i)) & 31];
    out[6] = 0;
    return 0;
}

int fj_revealed(uint32_t learned, int side) {
    int r = learned & 0x7fffcu ? 1 : 0;  /* any job given (ids 2-18): the Prologue is over for both sides (Dark Chapter 1 takes the seven away) */
    for (int i = 0; i < 5; i++) if (learned >> k_own[side == FJ_DARK][i] & 1) r = i + 2;  /* a later point implies the earlier ones */
    return r;
}

static int can(const fj_settings_t *s, int side, int j) { return s->cross || j <= 8 || (j & 1) != side; }  /* the game's own limit */
uint32_t fj_allowed(const fj_settings_t *s, const fj_draw_t *d, int side, uint32_t learned, int current) {
    if (s->nodraw == FJ_ANY_JOB) return learned;
    int r = fj_revealed(learned, side);
    uint32_t m = 0;
    for (int k = 1; k <= d->n; k++) if (s->reveal == FJ_REVEAL_START || r >= k) m |= 1u << d->job[side == FJ_DARK][k - 1];
    for (int j = 2; s->nodraw == FJ_OWN_CHOICE && j <= 18; j++) if (s->jobs >> (j - 2) & 1 && can(s, side == FJ_DARK, j)) m |= 1u << j;
    m &= learned;                           /* only what the game has given */
    if (s->freelancer || !m) m |= 1u << 1;  /* Freelancer until a drawn job is usable */
    if (current >= 0 && current < 20) m |= 1u << current;  /* the member's own job: the game's list needs it */
    return m & learned;
}

static uint32_t side_can(const fj_settings_t *s, const fj_draw_t *d, int side) {  /* the jobs a side can have before the two join */
    uint32_t m = 0;
    for (int k = 0; k < d->n; k++) m |= 1u << d->job[side][k];
    for (int j = JP_FIRST; s->nodraw && j <= JP_LAST; j++) if ((s->nodraw == FJ_ANY_JOB || s->jobs >> (j - 2) & 1) && can(s, side, j)) m |= 1u << j;
    return m;
}
int fj_tops(const fj_settings_t *in, const fj_draw_t *d, uint8_t top[JP_JOBS]) {
    static const uint8_t k_high[7] = {3, 5, 8, 10, 12, 15, 20};
    fj_settings_t n = *in;
    const fj_settings_t *s = &n;
    memset(top, JP_TOP, JP_JOBS);
    fj_normal(&n);
    if (s->tops == FJ_TOPS_OWN) memcpy(top + JP_FIRST, s->top, sizeof s->top);
    if (s->tops != FJ_TOPS_SHUFFLED) return s->tops != FJ_TOPS_STANDARD;
    uint64_t x = s->seed | 6ull << 40;
    for (int j = JP_FIRST; j <= JP_LAST; j++) top[j] = k_high[below(&x, 7)];
    for (int side = 0; side < 2; side++) {
        const uint32_t m = side_can(s, d, side);
        const int want = d->n ? 1 : (fj_jobs_count(m) + 2) / 3;
        int c[JP_JOBS], nc, got;
        if (d->n && top[d->job[side][0]] < 10) top[d->job[side][0]] = k_high[3 + below(&x, 4)];
        do {
            nc = got = 0;
            for (int j = JP_FIRST; j <= JP_LAST; j++) if (m >> j & 1) { if (top[j] == JP_TOP) got++; else c[nc++] = j; }
            if (got < want && nc) top[c[below(&x, (uint32_t)nc)]] = JP_TOP;
        } while (got < want && nc);
    }
    return 1;
}
int fj_low(const fj_settings_t *s) {
    fj_draw_t d;
    uint8_t top[JP_JOBS];
    if (fj_draw(s, &d) || !fj_tops(s, &d, top)) return 0;
    for (int side = 0; side < 2; side++) {
        const uint32_t m = side_can(s, &d, side);
        int high = 0;
        for (int j = JP_FIRST; j <= JP_LAST; j++) if (m >> j & 1 && top[j] > high) high = top[j];
        if (m && high <= 10) return 1;
    }
    return 0;
}

int fj_jobs_count(uint32_t jobs) { int n = 0; for (; jobs; jobs &= jobs - 1) n++; return n; }
void fj_final(const fj_settings_t *s, const fj_draw_t *d, fj_final_t *f) {
    uint32_t own[2] = {0, 0}, fb = 0;
    memset(f, 0, sizeof *f);
    if (!fj_has_draw(s)) return;
    for (int i = 0; i < 2; i++)
        for (int k = 0; k < d->n; k++) {
            const int j = d->job[i][k];
            if (s->forbidden && j == d->forbidden[i]) { fb |= 1u << j; continue; }
            own[i] |= 1u << j;
            if (k < 5 && j <= 16) f->there |= 1u << j;
        }
    f->pool[0] = own[0]; f->pool[1] = own[1];
    if (s->rule == FJ_RULE_FIXED || s->rule == FJ_RULE_NEWEST) return;
    for (int i = 0; i < 2 && !s->split; i++) {
        f->pool[i] = 0;
        for (int j = 2; j <= 18; j++) if ((own[0] | own[1]) >> j & 1 && can(s, i, j) && !(s->forbidden && j == d->forbidden[i])) f->pool[i] |= 1u << j;
    }
    uint64_t x = s->seed | 4ull << 40;
    while (s->njobs >= 4 && f->n < (int)sizeof f->extra) {
        int few[2], n = 0;
        uint8_t c[17];
        for (int i = 0; i < 2; i++) few[i] = fj_jobs_count(f->pool[i] & f->there) < 3;
        if (fj_jobs_count(f->there) >= 5 && !few[0] && !few[1]) break;
        for (int way = 0; way < 3 && !n; way++)  /* new and for both; new, for the side that is short; one the other side has */
            for (int j = 2; j <= 16; j++) {
                if (!(s->jobs >> (j - 2) & 1) || fb >> j & 1) continue;
                const int fresh = !(f->there >> j & 1), a = can(s, 0, j), b = can(s, 1, j), any = !few[0] && !few[1];
                if (way == 0 ? fresh && a && b : way == 1 ? fresh && ((a && (few[0] || any)) || (b && (few[1] || any)))
                             : (a && few[0] && !(f->pool[0] >> j & 1)) || (b && few[1] && !(f->pool[1] >> j & 1))) c[n++] = (uint8_t)j;
            }
        if (!n) break;
        const int j = c[below(&x, (uint32_t)n)];
        f->extra[f->n++] = (uint8_t)j;
        f->there |= 1u << j;
        for (int i = 0; i < 2; i++) if (can(s, i, j)) f->pool[i] |= 1u << j;
    }
    if (s->last != FJ_LAST_RANDOM || fj_jobs_count(f->there) <= 5) return;
    int t[17], n = 0, top = -1;
    uint32_t best = 0;  /* how many sets of five are as good as the best */
    for (int j = 2; j <= 16; j++) if (f->there >> j & 1) t[n++] = j;
    for (int pass = 0; pass < 2; pass++) {  /* count them, then take one; in the order of the numbers */
        uint64_t y = s->seed | 5ull << 40;
        uint32_t pick = pass ? below(&y, best) : 0;
        for (int a = 0; a < n; a++) for (int b = a + 1; b < n; b++) for (int g = b + 1; g < n; g++) for (int h = g + 1; h < n; h++) for (int i = h + 1; i < n; i++) {
            const uint32_t m = 1u << t[a] | 1u << t[b] | 1u << t[g] | 1u << t[h] | 1u << t[i];
            const int l = fj_jobs_count(m & f->pool[0]), k = fj_jobs_count(m & f->pool[1]), v = (l < 3 ? l : 3) + (k < 3 ? k : 3);
            if (!pass) { if (v > top) { top = v; best = 0; } best += v == top; }
            else if (v == top && !pick--) { f->five = m; return; }
        }
    }
}

uint32_t fj_rule_jobs(const fj_settings_t *s, const fj_draw_t *d, int side, int hero, uint32_t learned, uint32_t state) {
    uint32_t m = fj_allowed(s, d, side, learned, -1), one = 0;
    if (!fj_has_draw(s)) return m;
    side = side == FJ_DARK;
    m &= ~2u;
    if (s->forbidden && state & FJ_FINAL) m &= ~(1u << d->forbidden[side]);
    if (s->rule == FJ_RULE_FIXED || s->rule == FJ_RULE_NEWEST) {
        const int r = s->reveal == FJ_REVEAL_START ? d->n : fj_revealed(learned, side);
        for (int k = 0; k < d->n && k < r; k++) if (m >> d->job[side][k] & 1) one = 1u << d->job[side][k];  /* the newest usable */
        const int own = hero & 3;  /* heroes 0..3 Light, 4..7 Dark: the hero's own slot, wherever they stand */
        if (s->rule == FJ_RULE_FIXED && own < d->n && own < r && m >> d->job[side][own] & 1) one = 1u << d->job[side][own];
        m = one;
    } else if (state & FJ_JOINED) {
        fj_final_t f;
        fj_final(s, d, &f);
        uint32_t hid = 0, seen = 0;  /* a slot that is not revealed yet stays hidden */
        for (int i = 0; i < 2 && s->reveal != FJ_REVEAL_START; i++) for (int k = 0; k < d->n; k++) *(k < fj_revealed(learned, i) ? &seen : &hid) |= 1u << d->job[i][k];
        for (int i = 0; i < f.n; i++) seen |= 1u << f.extra[i];
        m = f.pool[side] & learned & ~(hid & ~seen);
        const uint32_t five = s->last == FJ_LAST_RANDOM ? f.five : s->last == FJ_LAST_CHOOSE ? state & 0x7fffcu : 0;
        if (five) m &= five;
    }
    return (m && !s->freelancer ? m : m | 2u) & learned;
}
static int fits(const uint32_t *m, int n, int i, uint32_t *tried, int8_t *who) {  /* hero i finds a job, others move if they must */
    for (int j = 2; j < 20; j++) {
        if (!(m[i] >> j & 1) || *tried >> j & 1) continue;
        *tried |= 1u << j;
        if (who[j] < 0 || fits(m, n, who[j], tried, who)) { who[j] = (int8_t)i; return 1; }
    }
    return 0;
}
void fj_party(const fj_settings_t *s, const fj_draw_t *d, uint32_t learned, uint32_t state, const fj_hero_t *h, int n, fj_party_t *o) {
    memset(o, 0, sizeof *o);
    if (s->nodraw == FJ_ANY_JOB) return;
    uint32_t m[8], used = 0, twice = 0, all = 0, near = 0;
    int k = 0, most = 0;
    int8_t who[20];
    memset(who, -1, sizeof who);
    for (int i = 0; i < n && i < 8; i++) {
        const int job = h[i].job;
        const uint32_t may = fj_rule_jobs(s, d, h[i].side, h[i].hero, learned, state), bit = job < 20 ? 1u << job : 0;
        /* Jobless is no fault, and neither is a job the story has taken away while nothing else is there */
        const int out = (s->forbidden && state & FJ_FINAL && job == d->forbidden[h[i].side == FJ_DARK]) || (state & FJ_JOINED && s->last && learned & bit);
        if (job != 1 && !(may & bit) && ((may & ~2u) || out)) o->wrong |= 1u << h[i].hero;
        if (job == 1 && s->freelancer) continue;  /* Jobless by choice */
        twice |= used & bit & may & ~2u;
        used |= bit & may & ~2u;
        m[k++] = may & ~2u;
    }
    if (s->rule != FJ_RULE_ALL_USED) return;
    for (int i = 0; i < k; i++) { uint32_t tried = 0; most += fits(m, k, i, &tried, who); all |= m[i]; }
    if (fj_jobs_count(used) >= most) return;
    for (int i = 0; i < n && i < 8; i++) {  /* free jobs for those who share or have none; if only a chain of changes helps: all free ones */
        const uint32_t may = fj_rule_jobs(s, d, h[i].side, h[i].hero, learned, state) & ~2u, bit = h[i].job < 20 ? 1u << h[i].job : 0;
        if (h[i].job == 1 && s->freelancer) continue;
        if (!(may & bit) || twice & bit) near |= may & ~used;
    }
    o->free = near ? near : all & ~used;
}

/* TEST FFD_FJ_LOG=1: what the game's list holds after CreateJobList (ids at menu + 0x370, count at + 0x3c0, both engines) and the save's bits */
void fj_lock_text(char *o, size_t n, const uint8_t *menu, const uint8_t *member, const uint8_t b[3]) {
    int32_t cnt, id;
    memcpy(&cnt, menu + 0x3c0, 4);
    int k = snprintf(o, n, "joblist: member %d side %d job %d list", member[0x30], member[0x32], member[0x34]);
    for (int i = 0; i < cnt && i < 20 && k < (int)n; i++) { memcpy(&id, menu + 0x370 + 4 * i, 4); k += snprintf(o + k, n - (size_t)k, " %d", id); }
    if (k < (int)n) snprintf(o + k, n - (size_t)k, " bits %02x%02x%02x", b[2], b[1], b[0]);
}

/* ---- the lock (spec 1.2): one run per process, set next to the place that takes the run's save folder */
static fj_settings_t g_lock;
static fj_draw_t g_lock_draw;
static int g_lock_on, g_lock_final, g_lock_joined;
static uint32_t g_lock_five;
static fj_final_t g_lock_last;
int fj_lock_set(const fj_settings_t *s) {
    g_lock_on = g_lock_final = g_lock_joined = 0;
    g_lock_five = 0;
    if (!s) return 0;
    if (fj_draw(s, &g_lock_draw) != 0) return -1;
    g_lock = *s;
    fj_final(s, &g_lock_draw, &g_lock_last);
    return g_lock_on = 1;
}
int fj_lock_on(void) { return g_lock_on; }
const fj_settings_t *fj_lock_settings(void) { return g_lock_on ? &g_lock : NULL; }
const fj_draw_t *fj_lock_draw(void) { return &g_lock_draw; }
static void (*g_lock_keep)(void);
void fj_lock_final_set(int on, void (*keep)(void)) { g_lock_final = on != 0; g_lock_keep = keep; }
void fj_lock_reached_final(void) { if (!g_lock_final && g_lock_keep) g_lock_keep(); g_lock_final = 1; }
int fj_lock_final(void) { return g_lock_final; }
const fj_final_t *fj_lock_last(void) { return &g_lock_last; }
void fj_lock_five_set(uint32_t five) { g_lock_five = five & 0x7fffcu; }
uint32_t fj_lock_five(void) { return g_lock.last == FJ_LAST_RANDOM ? g_lock_last.five : g_lock.last == FJ_LAST_CHOOSE ? g_lock_five : 0; }
void fj_lock_joined_set(int on) { g_lock_joined = on != 0; }
int fj_lock_joined(void) { return g_lock_on && g_lock_joined; }
int fj_lock_must_choose(void) { return g_lock_on && g_lock_joined && g_lock.last == FJ_LAST_CHOOSE && !g_lock_five && fj_jobs_count(g_lock_last.there) > 5; }
uint32_t fj_lock_state(void) { return (g_lock_final ? FJ_FINAL : 0) | (g_lock_joined ? FJ_JOINED | g_lock_five : 0); }
int fj_lock_cross(void) { return g_lock_on && g_lock.cross; }
int fj_lock_mask(uint8_t b[3], const uint8_t *member) {
    if (!g_lock_on || member[0x30] >= 8) return 0;
    uint32_t v = b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16;
    const uint32_t own = member[0x34] < 20 ? 1u << member[0x34] : 0;  /* the member's own job: the game's list needs it */
    v = (v & 0xf00000u) | fj_rule_jobs(&g_lock, &g_lock_draw, member[0x32] & 2 ? FJ_DARK : FJ_LIGHT, member[0x30], v & 0xfffffu, fj_lock_state()) | (own & v);
    b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); b[2] = (uint8_t)(v >> 16);
    return 1;
}
