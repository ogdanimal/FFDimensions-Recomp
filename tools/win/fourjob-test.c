/* Unit test of src/runtime/fourjob.c (tools/ci/host-checks.sh runs it): the spec's test vectors, a hash over 100,000 generated setups whose
 * value comes from the Python reference (fiesta_ref.py, decomp branch), the code's error checks and the job mask.
 *   cc -O1 -Wall -Werror -o fourjob-test tools/win/fourjob-test.c && ./fourjob-test */
#include "../../src/runtime/fourjob.c"
#include "../../src/runtime/fjoptions.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#define TOPS_GOLDEN 0x0d997d5f75a7b049ull  /* the top levels fj_tops draws for 100000 setups */
#define GOLDEN_FINAL 0x8e609826b62e56c3ull  /* the same over the final part of 3000 setups */
#define GOLDEN 0xc27f8ef8bb2c14a6ull  /* the reference's hash over generated(), see main */
static int g_fail;
#define OK(c, name) do { if (c) printf("PASS %s\n", name); else { printf("FAIL %s\n", name); g_fail = 1; } } while (0)

static void line(const fj_settings_t *s, uint32_t learned, int cur, char *o, size_t n) {
    char code[FJ_CODE_SIZE], chk[FJ_CHECK_SIZE];
    fj_draw_t d;
    const char *v = fj_validate(s);
    fj_encode(s, code);
    if (fj_draw(s, &d)) { snprintf(o, n, "%s none %s", code, v ? v : "-"); return; }
    fj_check(s, chk);
    int k = snprintf(o, n, "%s %s %s", code, chk, v ? v : "-");
    for (int i = 0; i < 2; i++) {
        for (int j = 0; j < d.n; j++) k += snprintf(o + k, n - (size_t)k, "%c%d", j ? ',' : ' ', d.job[i][j]);
        k += snprintf(o + k, n - (size_t)k, " x%d r%d a%05x", d.forbidden[i], fj_revealed(learned, i), fj_allowed(s, &d, i, learned, cur));
    }
}
/* setup i of the generated set: fields from one splitmix64 stream, any combination, playable or not; the reference's order of drawing */
static uint32_t generated(uint64_t *x, fj_settings_t *s, int *cur) {
    static const uint32_t set[4] = {FJ_ALL_JOBS, FJ_CLASSIC, FJ_MAGIC, FJ_NO_MAGIC};
    fj_defaults(s);
    s->seed = (uint64_t)below(x, 1u << 20) << 20; s->seed |= below(x, 1u << 20);
    s->njobs = 1 + below(x, 6); s->jobs = set[below(x, 4)];
    s->shared = below(x, 2); s->late = below(x, 2); s->reveal = below(x, 2);
    s->nodraw = below(x, 8) == 0; s->rule = below(x, 4);
    s->dup = below(x, 2); s->freelancer = below(x, 2); s->forbidden = below(x, 2); s->cross = below(x, 2);
    if (below(x, 2)) {
        s->chests = below(x, 2); s->shops = below(x, 2); s->spells = below(x, 2); s->prices = below(x, 2);
        s->exp = below(x, 9); s->gil = below(x, 9); s->ap = below(x, 9); s->encounters = below(x, 9);
        s->speed = below(x, 7); s->difficulty = below(x, 3); s->levelcap = below(x, 3);
        s->run = below(x, 2); s->invincible = below(x, 2); s->refill = below(x, 2); s->addgil = below(x, 2);
    }
    uint32_t learned = below(x, 1u << 20);
    *cur = (int)below(x, 20);
    return learned;
}
static void raw(bits_t *c, char *o) {  /* bits + a right checksum -> a code */
    put_bits(c, crc12(c, c->at), 12);
    int n = c->at / 5;
    c->at = 0;
    for (int i = 0; i < n; i++) *o++ = k_a32[get_bits(c, 5)];
    *o = 0;
}
static int raw_decode(unsigned head, int parts, int bit, fj_settings_t *r) {  /* a standard code with head's 8 bits, all-standard parts, one bit turned (-1: none) */
    fj_settings_t s;
    bits_t c = {{0}, 0};
    char t[64];
    fj_defaults(&s);
    put_bits(&c, head, 8); put_bits(&c, 5, 40);
#define X(bits, name, std, max) put_bits(&c, s.name, bits);
    if (parts & 1) { FJ_JOB_FIELDS(X) }
    if (parts & 2) { FJ_RULE_FIELDS(X) }
    if (parts & 4) { FJ_WORLD_FIELDS(X) }
    if (parts & 8) { FJ_FOE_FIELDS(X) FJ_SAVE_FIELDS(X) }
#undef X
    if (bit >= 0) c.b[bit >> 3] ^= (uint8_t)(0x80 >> (bit & 7));
    raw(&c, t);
    if (parts & 16) strcat(t, "00000000");  /* as long as with a fifth part */
    return fj_decode(t, r);
}

static int all_play(const fj_settings_t *s) { (void)s; return 1; }
/* the setup pages (fjoptions.c): from random setups with every option stepped both ways */
static void options(void) {
    uint64_t x = 5;
    int lost = 0, same = 0, back = 0, grey = 0, text = 0, late = 0, n = 0;
    for (int i = 0; i < 20000; i++) {
        fj_settings_t s, t, w, v;
        fo_plays_fn plays = i & 1 ? all_play : fj_ready;
        fj_defaults(&s);
        s.seed = 1 + below(&x, 1u << 30);
        for (int k = 0; k < 6; k++) { int o = (int)below(&x, FO_COUNT); if (fo_shown(o, plays)) fo_step(&s, o, below(&x, 2) ? 1 : -1, plays); }
        int o = (int)below(&x, FO_COUNT);
        char a[FJ_CODE_SIZE], b[FJ_CODE_SIZE], q[400];
        fj_encode(&s, a);
        if (!plays(&s)) late++;
        t = s;
        if (fo_picks(&s, o)) continue;  /* it opens a page */
        int moved = fo_step(&t, o, 1, plays);
        if (fo_grey(&s, o)) { grey += moved || !fj_same(&t, &s); continue; }
        if (!fo_shown(o, plays)) { grey += moved; continue; }
        if (!moved) { lost++; if (lost < 4) printf("lost %s %s\n", fo_name(o), a); continue; }
        n++;
        fj_encode(&t, b);
        if ((!strcmp(a, b) || !strcmp(fo_value(&t, o), fo_value(&s, o))) && same < 4) printf("same %s %s %s\n", fo_name(o), a, b);
        same += !strcmp(a, b) || !strcmp(fo_value(&t, o), fo_value(&s, o));  /* another value = another code */
        if (!fj_validate(&t)) { w = t; fj_normal(&w); same += fj_decode(b, &v) || !fj_same(&v, &w); }
        w = t;
        back += !fo_step(&w, o, -1, plays) || strcmp(fo_value(&w, o), fo_value(&s, o));
        fo_text(&t, q, sizeof q);
        fj_defaults(&v);
        w = t; fj_normal(&w); v.seed = w.seed;
        w.exp = v.exp; w.gil = v.gil; w.ap = v.ap; w.droplow = w.drophigh = w.stealrate = 0; w.encounters = v.encounters; w.speed = v.speed; w.difficulty = v.difficulty; w.levelcap = v.levelcap; w.run = w.invincible = w.refill = w.addgil = w.follow = w.tops = w.story = w.movejp = w.extrajp = 0; memset(w.top, JP_TOP, sizeof w.top);
        char z[400];
        fo_shuffle_text(&t, z, sizeof z);
        text += (z[0] == 0) == fj_shuffles(&w) || strlen(z) > 200;
#define X(bits, name, std, max) w.name = std;
        FJ_WORLD_FIELDS(X) FJ_FOE_FIELDS(X) FJ_SAVE_FIELDS(X)
#undef X
        v.seed = w.seed;
        if (fj_shuffles(&t) && w.nodraw == FJ_ANY_JOB) w.nodraw = v.nodraw;  /* a run that only shuffles says nothing about jobs */
        text += (q[0] == 0) != fj_same(&w, &v) || strlen(q) > 230 || !fo_help(&t, o)[0];
    }
    OK(!lost && !same && n > 5000, "every option step gives another value, another code, and comes back from it");
    OK(!back, "one step on and one back is the same value");
    OK(!grey, "a greyed or hidden option does not move");
    OK(!late, "the pages never leave what this version plays");
    OK(!text, "the summary names what is not standard");
    fj_settings_t s, k;
    fj_defaults(&s); s.seed = 7; s.dup = 1; s.njobs = 3;
    fo_step(&s, FO_DRAW, 1, all_play);
    int e = s.nodraw && fo_grey(&s, FO_NJOBS) && fo_grey(&s, FO_FORBIDDEN) && !fo_grey(&s, FO_CROSS) && !fo_grey(&s, FO_EXP) && !strcmp(fo_value(&s, FO_NJOBS), "4");
    fo_step(&s, FO_DRAW, -1, all_play);
    OK(e && !s.nodraw && s.dup && s.njobs == 3 && s.seed == 7, "job draw off greys the job options, on again brings them back");
    fj_defaults(&s); s.njobs = 5; e = 0;
    for (int i = 0; i < 6; i++) { fo_step(&s, FO_RULE, 1, all_play); e |= 1 << s.rule; }
    OK(e == (1 << FJ_RULE_ANY | 1 << FJ_RULE_NEWEST), "five jobs: only Any mix and All on the newest");
    fj_defaults(&s); s.njobs = 2; e = 0;
    for (int i = 0; i < 6; i++) { fo_step(&s, FO_RULE, -1, all_play); e |= 1 << s.rule; }
    OK(e == (1 << FJ_RULE_ANY | 1 << FJ_RULE_NEWEST | 1 << FJ_RULE_ALL_USED), "two jobs: no Fixed per hero");
    fj_defaults(&s); s.njobs = 1; e = fo_grey(&s, FO_FORBIDDEN) != NULL; s.njobs = 4; s.rule = FJ_RULE_NEWEST; e += fo_grey(&s, FO_FORBIDDEN) != NULL; s.rule = FJ_RULE_ANY; e += !fo_grey(&s, FO_FORBIDDEN);
    OK(e == 3, "the forbidden job needs two jobs and another rule");
    fj_defaults(&s); s.jobs = FJ_CLASSIC; s.njobs = 6; k = s; k.shared = 1; k.jobs = FJ_MAGIC;
    OK(!fj_validate(&s) && fj_validate(&k) && !strcmp(fj_validate(&k), "The job set is too small for this many jobs."), "a set that is too small stops the start");
    OK(fo_shown(FO_CROSS, fj_ready) && fo_shown(FO_RULE, fj_ready) && fo_shown(FO_FORBIDDEN, fj_ready) && fo_shown(FO_CHESTS, fj_ready) && fo_shown(FO_ORDER, fj_ready) && fo_shown(FO_BOSSES, fj_ready) && fo_shown(FO_ADDGIL, fj_ready) && fo_shown(FO_RULE, all_play), "the options this version plays are shown");
}

/* ---- the promise of 0.9.0 (docs/decomp/ALLJOBS-SPEC-B162.md 9): what a code meant once it means for ever. Everything the job options decide, for
 * codes of every kind: the options read from the code, "Check", the jobs in story order, the forbidden ones, and which jobs each hero may take after every
 * chapter up to the end. The Shuffle's codes: tools/smoke/shuffle-frozen.txt */
static void said(char *o, size_t n, const char *f, ...) {
    size_t l = strlen(o);
    va_list a;
    va_start(a, f);
    if (l < n) vsnprintf(o + l, n - l, f, a);
    va_end(a);
}
static int tell(const char *code, char *o, size_t n) {
    static const uint8_t gives[10] = {9, 10, 11, 12, 13, 14, 15, 16, 18, 17};  /* chapter by chapter, as the story does */
    fj_settings_t s, d;
    fj_draw_t w;
    fj_final_t f;
    char k[FJ_CHECK_SIZE];
    uint32_t learned = 0x1fe, five = 0;
    o[0] = 0;
    if (fj_decode(code, &s) || fj_draw(&s, &w) || fj_check(&s, k)) return -1;
    fj_defaults(&d);
#define X(bits, name, std, max) if (s.name != d.name) said(o, n, #name "=%u ", s.name);
    FJ_JOB_FIELDS(X) FJ_RULE_FIELDS(X) FJ_WORLD_FIELDS(X) FJ_FOE_FIELDS(X) FJ_SAVE_FIELDS(X)
#undef X
    said(o, n, "%s ", k);
    for (int i = 0; i < 2 && w.n; i++) { for (int q = 0; q < w.n; q++) said(o, n, q ? ",%d" : "%d", w.job[i][q]); said(o, n, "x%d ", w.forbidden[i]); }
    for (int c = -1; c < 12; c++) {  /* the Prologue, ten gifts, the final part, both sides together */
        uint32_t st = 0;
        if (c >= 0 && c < 10) learned |= 1u << gives[c];
        if (c >= 10) st = FJ_FINAL;
        if (c == 11) {
            st |= FJ_JOINED;
            if (fj_has_draw(&s)) {
                fj_final(&s, &w, &f);
                five = f.five;
                for (int j = 2; j < 19 && s.last == FJ_LAST_CHOOSE && fj_jobs_count(five) < 5; j++) five |= f.there & 1u << j;  /* the player takes the first five */
                st |= five;
                said(o, n, "/ %x %x %x ", f.pool[0], f.pool[1], five);
            }
        }
        said(o, n, "|");
        for (int side = 0; side < 2; side++) {
            uint32_t m[4];
            int same = 1;
            for (int h = 0; h < 4; h++) { m[h] = fj_rule_jobs(&s, &w, side ? FJ_DARK : FJ_LIGHT, side * 4 + h, learned, st); same &= m[h] == m[0]; }
            for (int h = 0; h < (same ? 1 : 4); h++) said(o, n, h ? ":%x" : side ? " %x" : "%x", m[h]);
        }
    }
    return 0;
}
static void frozen(int make) {
    static const struct { const char *code, *what; } k[] = {
#include "fiesta-frozen.inc"
    };
    char t[2000];
    int bad = 0, n = (int)(sizeof k / sizeof *k);
    for (int i = 0; i < n; i++) {
        if (tell(k[i].code, t, sizeof t)) { bad++; printf("%s can't be read\n", k[i].code); continue; }
        if (make) printf("    {\"%s\",\n     \"%s\"},\n", k[i].code, t);
        else if (strcmp(t, k[i].what)) { bad++; printf("%s\n  was %s\n  now %s\n", k[i].code, k[i].what, t); }
    }
    if (!make) OK(!bad && n >= 12, "codes that are out: the same options, jobs and party rules as in 0.9.0");
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "--frozen")) { frozen(1); return 0; }  /* prints the lines of fiesta-frozen.inc as they are now: only for NEW codes */
    frozen(0);
    char o[300];
    fj_settings_t s, r;
    (void)argc; (void)argv;
    static const struct { const char *code, *chk; uint8_t job[2][FJ_MAX], fb[2]; int ready; } v[] = {
        {"FFD-6000-0000-02DX", "H4Y6WN", {{2, 3, 11, 13}, {3, 5, 6, 10}}, {0, 0}, 2},
        {"FFD-6000-0000-04DJ", "0JR4XF", {{4, 6, 7, 3}, {5, 6, 4, 10}}, {0, 0}, 2},
        {"FFD-6093-8NKR-KBX4", "8B9EQ3", {{2, 9, 5, 13}, {6, 4, 7, 5}}, {0, 0}, 2},
        {"FFD-63ZZ-ZZZZ-ZXPX", "N3G8P1", {{3, 2, 9, 7}, {7, 8, 10, 4}}, {0, 0}, 2},
        {"FFD-7000-0000-5AFZ-ZY00-012Z", "VTEKBB", {{7, 5, 4, 2}, {7, 5, 4, 2}}, {0, 0}, 2},
        {"FFD-7000-0000-5BFZ-ZX08-03RE", "52JDKT", {{5, 6, 2, 11, 3, 4}, {18, 8, 16, 4, 7, 6}}, {0, 0}, 2},
        {"FFD-7000-0000-0YZZ-ZW09-00K3", "Y6V6K5", {{7, 6, 9, 4, 5}, {6, 7, 5, 14, 8}}, {7, 7}, 2},
        {"FFD-7000-0000-0WZZ-ZW0C-0252", "P0SE87", {{7}, {6}}, {0, 0}, 2},
        {"FFD-7000-0000-CF00-BW08-0372", "TFQ8NE", {{3, 4, 6, 2, 8, 5}, {6, 4, 8, 2, 3, 5}}, {0, 0}, 2},
        {"FFD-7000-0000-CACA-F008-038T", "PH799G", {{5, 6, 11, 8}, {8, 5, 6, 7}}, {0, 0}, 2},
        {"FFD-7000-0000-C63N-GW0G-0338", "D2892X", {{3, 4, 9, 2}, {3, 2, 4, 10}}, {0, 0}, 2},
        {"FFD-7000-0000-0PFZ-ZW08-G3GQ", "G34YHN", {{3, 5, 8, 9}, {4, 2, 10, 8}}, {0, 0}, 2},
        {"FFD-7093-8NKR-KAFZ-ZW08-G3KS", "MVRJF2", {{2, 9, 6, 13}, {6, 4, 8, 7}}, {0, 0}, 2},
        {"FFD-7000-0000-1FFZ-ZW08-G1NZ", "5YMH29", {{4, 3, 5, 11, 7, 14}, {5, 9, 11, 12, 4, 6}}, {0, 0}, 2},
        {"FFD-7000-0000-1KFZ-ZY08-G06B", "7XM91M", {{4, 6, 11, 2, 9, 10}, {4, 6, 11, 2, 9, 10}}, {0, 0}, 2},
        {"FFD-7000-0000-1PFZ-ZX08-G0GX", "DZ1Q4E", {{4, 18, 8, 9}, {16, 7, 12, 15}}, {0, 0}, 2},
        {"FFD-7000-0000-02FZ-ZW18-035Z", "TTMAF7", {{0}, {0}}, {0, 0}, 2},
        {"FFD-7G00-0000-02FZ-ZW18-G112-4200-0399", "68YHP0", {{0}, {0}}, {0, 0}, 2},
        {"FFD-7800-0000-2PFZ-ZW18-0100-0000-00K4", "RBYZH3", {{0}, {0}}, {0, 0}, 2},
        {"FFD-6G00-0000-2R43-3NF0-01HT", "DR4PFC", {{4, 6, 2, 13}, {6, 5, 8, 4}}, {0, 0}, 2},
        {"FFD-7800-0000-2YFZ-ZW8T-G10H-8000-0037", "6B0JRV", {{8, 3, 4, 12}, {4, 10, 6, 11}}, {0, 0}, 2},
        {"FFD-7000-0000-0PFZ-ZW08-42JQ", "DAPP0B", {{3, 5, 8, 7}, {4, 2, 8, 6}}, {0, 0}, 2},
        {"FFD-7000-0000-0TFZ-ZW09-R13Q", "N5FPG6", {{4, 5, 9, 8}, {4, 2, 12, 5}}, {5, 2}, 2},
        {"FFD-7000-0000-12FZ-ZY08-02S6", "8DNTCB", {{2, 3, 6, 7}, {2, 3, 6, 7}}, {0, 0}, 2},
        {"FFD-7000-0000-0YFZ-ZW09-A03Q", "R1GG32", {{7, 6, 9, 4}, {6, 7, 5, 14}}, {6, 5}, 2},
        {"FFD-7000-0000-17FZ-ZW08-80KZ", "2MCHED", {{5, 3, 6, 2, 9, 4}, {8, 10, 7, 2, 3, 14}}, {0, 0}, 2},
    };
    for (size_t i = 0; i < sizeof v / sizeof v[0]; i++) {
        char c[FJ_CODE_SIZE], k[FJ_CHECK_SIZE];
        fj_draw_t d;
        int ok = !fj_decode(v[i].code, &s) && !fj_encode(&s, c) && !strcmp(c, v[i].code) && !fj_check(&s, k) && !strcmp(k, v[i].chk) && !fj_draw(&s, &d)
              && !memcmp(d.job, v[i].job, sizeof d.job) && !memcmp(d.forbidden, v[i].fb, 2) && fj_ready(&s) == (v[i].ready == 2);  /* 2 = this version plays it */
        OK(ok, v[i].code);
    }
    uint64_t x = 20261222, h = FNV0;
    int cur, bad = 0;
    for (int i = 0; i < 100000; i++) {
        uint32_t learned = generated(&x, &s, &cur);
        fj_settings_t in = s;
        fj_normal(&s);  /* the settings as a code holds them */
        line(&s, learned, cur, o, sizeof o);
        h = fnv(h, o, strlen(o));
        char c[FJ_CODE_SIZE];
        fj_encode(&in, c);  /* the encoder does the same by itself */
        memset(&r, 0, sizeof r);
        if (fj_validate(&s) ? fj_decode(c, &r) == 0 : fj_decode(c, &r) || !fj_same(&r, &s)) bad++;
    }
    printf("hash %016llx\n", (unsigned long long)h);
    OK(h == GOLDEN, "100000 setups as the reference");
    OK(!bad, "code round trip, unplayable setups refused");
    long acc = 0, tried = 0;
    for (size_t q = 0; q < sizeof v / sizeof v[0]; q++) {
        const char *good = v[q].code;
        char t[FJ_CODE_SIZE];
        for (int i = 4; good[i]; i++) {
            if (good[i] == '-') continue;
            for (int k = 0; k < 32; k++) if (k_a32[k] != good[i]) { strcpy(t, good); t[i] = k_a32[k]; acc += fj_decode(t, &r) != -1; tried++; }
            int n = good[i + 1] == '-' ? i + 2 : i + 1;
            if (good[n] && good[n] != good[i]) { strcpy(t, good); t[i] = good[n]; t[n] = good[i]; acc += fj_decode(t, &r) != -1; tried++; }
        }
    }
    OK(!acc && tried > 12000, "every wrong character and every swapped pair is noticed");
    OK(!fj_decode(" ffd 60938nkr\tkbx4\r\n", &r) && !fj_decode("6O938NKRKBX4", &r) && !fj_decode("\xe2\x80\x94" "60938NKRKBX4", &r) && r.seed == 0x123456789a, "typed forms accepted");
    fj_settings_t keep = r;
    OK(fj_decode("", &r) == -1 && fj_decode("FFD", &r) == -1 && fj_decode("FFD-6093-8NKR-KBX", &r) == -1 && fj_decode("FFD-6093-8NKR-KBX44", &r) == -1 && fj_decode("FFD-6093-8NKR-KBXU", &r) == -1
       && fj_decode("FFDFFDFFDFFDFFDFFDFFDFFDFFDFFDFFDFFDFFDFFDFFDFFD", &r) == -1 && fj_same(&keep, &r), "bad codes refused, settings untouched");
    OK(fj_decode("FFD-44HMA-SW9N7-ZZY04-000MD", &r) == -1 && fj_decode("FFD-24HMAS-W9N7ZZ-Y0405N", &r) == -1, "the two test forms before are no codes any more");
    int e = 0;
    fj_defaults(&s); s.nodraw = 3; e += fj_encode(&s, o) == -1; s.nodraw = 0; s.njobs = 7; e += fj_encode(&s, o) == -1; s.njobs = 4; s.seed = 1ull << 40; e += fj_encode(&s, o) == -1 && fj_validate(&s) != NULL;
    s.seed = 0; s.jobs = 0x1fffe; e += fj_encode(&s, o) == -1; s.jobs = FJ_ALL_JOBS; s.exp = 15; e += fj_encode(&s, o) == -1; s.exp = 2; s.randver = 1; e += fj_encode(&s, o) == -1;
    OK(e == 6, "out of range and other job sets refused");
    /* right checksum, but .. */
    {   /* "Same job twice" and "Forbidden job": a side always has a job left */
        uint64_t y = 77;
        int none = 0, no = 0, tried = 0;
        for (int i = 0; i < 200000; i++) {
            fj_settings_t w;
            fj_draw_t e;
            fj_defaults(&w);
            w.seed = (uint64_t)below(&y, 1u << 20) << 20; w.seed |= below(&y, 1u << 20);
            w.njobs = 2 + (uint32_t)i % 5; w.shared = i / 5 % 2; w.dup = w.forbidden = 1; w.cross = below(&y, 2); w.late = below(&y, 2);
            fj_normal(&w);
            if (fj_validate(&w) || fj_draw(&w, &e)) continue;
            tried++;
            for (int k = 0; k < 2; k++) { int left = 0; for (int q = 0; q < e.n; q++) left |= e.job[k][q] != e.forbidden[k]; none += !left; no += !e.forbidden[k]; }
        }
        OK(tried > 190000 && !none && no > 1000, "a side whose jobs are all the same has no forbidden job");
    }
    OK(raw_decode(0x30, 0, -1, &r) == 0 && r.seed == 5, "a code built by hand");
    OK(raw_decode(0x20, 0, -1, &r) == -2 && raw_decode(0x50, 0, -1, &r) == -2, "another form: a newer version's");
    OK(raw_decode(0x38, 0, -1, &r) == -1 && raw_decode(0x30, 1, -1, &r) == -1 && raw_decode(0x3c, 1, -1, &r) == -1 && raw_decode(0x32, 0, -1, &r) == -1 && raw_decode(0x3f, 7, -1, &r) == -1 && raw_decode(0x3f, 31, -1, &r) == -1, "length and parts differ: no code");
    OK(raw_decode(0x38, 1, -1, &r) == -2 && raw_decode(0x34, 2, -1, &r) == -2 && raw_decode(0x3c, 3, 87, &r) == -2 && raw_decode(0x32, 4, -1, &r) == -2 && raw_decode(0x31, 8, -1, &r) == -2, "a part that is all standard, a spare bit");
    OK(raw_decode(0x32, 4, 49, &r) == 0 && r.chests == 1 && raw_decode(0x32, 4, 48, &r) == -2 && raw_decode(0x32, 4, 51, &r) == -2 && raw_decode(0x31, 8, 49, &r) == 0 && r.foes == 1 && raw_decode(0x31, 8, 50, &r) == -2, "the randomizer's parts: light chests and monsters can be read; levels and options for later need a newer version");
    OK(raw_decode(0x38, 1, 48 + 3 + 16, &r) == -2 && raw_decode(0x38, 1, 48 + 22, &r) == -2, "another job set, reveal 2");
    {   /* nodraw is bit 48 + 26 of the code, both sides 48 + 32: a seed nobody uses is refused, seed 0 is taken */
        bits_t c = {{0}, 0};
        char t[2][64];
        for (int k = 0; k < 2; k++) {
            memset(&c, 0, sizeof c); fj_defaults(&s); s.nodraw = 1;
            put_bits(&c, 0x38, 8); put_bits(&c, (uint64_t)k, 40);
#define X(bits, name, std, max) put_bits(&c, s.name, bits);
            FJ_JOB_FIELDS(X)
#undef X
            raw(&c, t[k]);
        }
        OK(fj_decode(t[0], &r) == 0 && r.nodraw && fj_decode(t[1], &r) == -2, "no draw, no randomizer: seed 0 only");
    }
    fj_draw_t d;
    int early = 0;
    for (int i = 0; i < 20000; i++) {  /* jobs from both sides: slot k holds only what the story has given when it opens (ids in story order; 17 and 18 not proven) */
        static const uint8_t own[2][FJ_MAX] = {{8, 9, 11, 13, 15, 17}, {8, 10, 12, 14, 16, 18}};
        fj_defaults(&s); s.seed = ((uint64_t)i * 0x9e3779b1u) & 0xffffffffffull; s.cross = 1; s.njobs = 6; s.shared = (uint32_t)i & 1;
        if (fj_draw(&s, &d)) { early++; continue; }
        for (int q = 0; q < 2; q++) for (int k = 0; k < 6; k++) early += d.job[q][k] > own[q][k] || d.job[q][k] == (q ? 17 : 18);
        early += d.job[0][0] < 2 || d.job[0][0] > 8 || d.job[1][0] < 2 || d.job[1][0] > 8;
    }
    OK(!early, "jobs from both sides: never before the story gives them, slot 1 is one of the seven");
    fj_defaults(&s); fj_draw(&s, &d);  /* seed 0: Light 2 3 11 13, Dark 3 5 6 10 */
    OK(fj_allowed(&s, &d, FJ_LIGHT, 0x002, 1) == 0x002, "nothing given: Freelancer");
    OK(fj_allowed(&s, &d, FJ_LIGHT, 0x1fe, 1) == 0x006 && fj_allowed(&s, &d, FJ_LIGHT, 0x1fe, 2) == 0x004, "Prologue: slot 1, Freelancer only for who still is one");
    OK(fj_allowed(&s, &d, FJ_LIGHT, 0x3fe, 2) == 0x00c && fj_allowed(&s, &d, FJ_DARK, 0x3fe, 3) == 0x008, "Chapter 1 Light: slot 2 for Light only");
    OK(fj_allowed(&s, &d, FJ_DARK, 0x202, 3) == 0x002 && fj_revealed(0x202, FJ_LIGHT) == 2 && fj_revealed(0x202, FJ_DARK) == 1, "Dark Chapter 1 takes the seven away: slot 1 stays revealed, only Freelancer usable");
    OK(!fj_revealed(0x80003, FJ_LIGHT) && !fj_revealed(0x80003, FJ_DARK), "jobs 0, 1 and 19 (guests) reveal nothing");
    s.nodraw = 1; fj_draw(&s, &d); OK(!d.n && fj_allowed(&s, &d, FJ_LIGHT, 0x3ff, 2) == 0x3ff, "no draw: every job the game has given"); s.nodraw = 0; fj_draw(&s, &d);
    {   /* the party rules, seed 0: Light 2 3 11 13, Dark 3 5 6 10 */
        const uint32_t A = 0x1fe, B = 0x3fe | 1u << 10 | 1u << 11, C = 0x7fffe;  /* Prologue; Chapter 2; everything */
        #define RJ(side, hero, l, f) fj_rule_jobs(&s, &d, side, hero, l, f)
        s.rule = FJ_RULE_NEWEST;
        OK(RJ(FJ_LIGHT, 0, 2, 0) == 2 && RJ(FJ_LIGHT, 0, A, 0) == 1u << 2 && RJ(FJ_LIGHT, 3, B, 0) == 1u << 11 && RJ(FJ_LIGHT, 1, C, 1) == 1u << 13 && RJ(FJ_DARK, 5, C, 1) == 1u << 10, "All on the newest: the newest usable job only");
        s.rule = FJ_RULE_FIXED;
        OK(RJ(FJ_LIGHT, 0, C, 0) == 1u << 2 && RJ(FJ_LIGHT, 3, C, 0) == 1u << 13 && RJ(FJ_DARK, 4, C, 0) == 1u << 3 && RJ(FJ_DARK, 7, C, 0) == 1u << 10, "Fixed per hero: the hero's own slot");
        OK(RJ(FJ_LIGHT, 3, A, 0) == 1u << 2 && RJ(FJ_LIGHT, 3, B, 0) == 1u << 11 && RJ(FJ_LIGHT, 1, B, 0) == 1u << 3, "Fixed: the newest usable job until the own one is there");
        s.freelancer = 1; OK(RJ(FJ_LIGHT, 0, C, 0) == (1u << 2 | 2), "Fixed with Jobless always allowed"); s.freelancer = 0;
        s.rule = FJ_RULE_ANY; s.forbidden = 1; fj_draw(&s, &d);
        const uint32_t all = 1u << 2 | 1u << 3 | 1u << 11 | 1u << 13, fb = 1u << d.forbidden[0];
        OK(d.forbidden[0] && RJ(FJ_LIGHT, 0, C, 0) == all && RJ(FJ_LIGHT, 0, C, 1) == (all & ~fb), "the forbidden job is out only in the final part");
        s.rule = FJ_RULE_FIXED; { int k = 0; while (d.job[0][k] != d.forbidden[0]) k++; uint32_t m = RJ(FJ_LIGHT, k, C, 1); OK(m && !(m & (fb | 2)) && !(m & (m - 1)), "Fixed: a hero whose own job is forbidden takes the newest other one"); }
        s.forbidden = 0; fj_draw(&s, &d);
        fj_hero_t h[5] = {{0, 0, 2}, {1, 0, 3}, {2, 0, 11}, {3, 0, 13}, {4, 1, 3}};
        fj_party_t p;
        #define PT(l, f, n) fj_party(&s, &d, l, f, h, n, &p)
        PT(C, 0, 5); OK(!p.wrong && !p.free, "Fixed: everyone in their own job");
        h[1].job = 2; PT(C, 0, 5); OK(p.wrong == 2 && !p.free, "Fixed: one hero in another's job");
        h[1].job = 1; PT(C, 0, 5); OK(!p.wrong, "Jobless is no fault");
        s.rule = FJ_RULE_ALL_USED; h[1].job = 2;
        PT(C, 0, 4); OK(!p.wrong && p.free == 1u << 3, "Every job used, four heroes: the job nobody has");
        PT(C, 0, 2); OK(p.free == (1u << 3 | 1u << 11 | 1u << 13), "two heroes in one job while others are free");
        PT(A, 0, 2); OK(!p.free && !p.wrong, "Prologue: one job is there, two may share it");
        h[1].job = 3; PT(C, 0, 2); OK(!p.free, "two heroes, two jobs");
        h[1].job = 1; PT(C, 0, 2); OK(p.free == (1u << 3 | 1u << 11 | 1u << 13), "a Jobless hero counts"); s.freelancer = 1; PT(C, 0, 2); OK(!p.free, "unless Jobless is always allowed"); s.freelancer = 0;
        PT(2, 0, 5); OK(!p.wrong && !p.free, "the story has taken the jobs away: nobody is told off");
        /* the final part, the sides have joined: Light 2 3 11 13, Dark 3 5 6 10; together 2 3 5 6 for all, 11 13 Light, 10 Dark */
        #define J FJ_JOINED
        fj_defaults(&s); fj_draw(&s, &d);
        const uint32_t both = 1u << 2 | 1u << 3 | 1u << 5 | 1u << 6, lt = both | 1u << 11 | 1u << 13, dk = both | 1u << 10;
        OK(RJ(FJ_LIGHT, 0, C, J) == lt && RJ(FJ_DARK, 4, C, J) == dk && RJ(FJ_LIGHT, 0, C, 0) == all, "shared: every hero takes any job of the run the game allows");
        s.split = 1; OK(RJ(FJ_LIGHT, 0, C, J) == all && RJ(FJ_DARK, 4, C, J) == (1u << 3 | 1u << 5 | 1u << 6 | 1u << 10), "not shared: each side its own draw"); s.split = 0;
        s.forbidden = 1; fj_draw(&s, &d); OK(!(RJ(FJ_LIGHT, 0, C, J | FJ_FINAL) >> d.forbidden[0] & 1) && !(RJ(FJ_DARK, 4, C, J | FJ_FINAL) >> d.forbidden[1] & 1), "a side's forbidden job does not come back through the other side"); s.forbidden = 0; fj_draw(&s, &d);
        s.rule = FJ_RULE_ALL_USED;
        h[0] = (fj_hero_t){0, 0, 2}; h[1] = (fj_hero_t){1, 0, 3}; h[2] = (fj_hero_t){2, 0, 11}; h[3] = (fj_hero_t){4, 1, 3}; h[4] = (fj_hero_t){5, 1, 10};
        PT(C, J, 5); OK(p.free == (1u << 5 | 1u << 6 | 1u << 13), "five fighters: a Light and a Dark hero in one job");
        h[3].job = 5; PT(C, J, 5); OK(!p.free && !p.wrong, "five fighters, five jobs");
        s.split = 1; h[3].job = 3; PT(C, J, 5); OK(p.free == (1u << 5 | 1u << 6 | 1u << 13), "not shared: only what one of the two may take"); s.split = 0; s.rule = FJ_RULE_ANY;
        s.last = FJ_LAST_CHOOSE;
        const uint32_t F = 1u << 2 | 1u << 3 | 1u << 6 | 1u << 11 | 1u << 13;
        OK(RJ(FJ_LIGHT, 0, C, J | F) == F && RJ(FJ_DARK, 4, C, J | F) == (1u << 2 | 1u << 3 | 1u << 6) && RJ(FJ_LIGHT, 0, C, J) == lt && RJ(FJ_LIGHT, 0, C, F) == all, "five chosen jobs; no limit before the choice or in a save before the merge");
        PT(C, J | F, 5); OK(p.wrong == 1u << 5, "a hero outside the five");
        s.last = FJ_LAST_RANDOM; { fj_final_t f; fj_final(&s, &d, &f); OK(fj_jobs_count(f.five) == 5 && fj_jobs_count(f.five & f.pool[0]) >= 3 && fj_jobs_count(f.five & f.pool[1]) >= 3 && RJ(FJ_LIGHT, 0, C, J) == (f.five & lt), "random five: from the code, three or more for each side"); }
        s.last = 0;
        {   /* further jobs: how many there are at the merge, over many codes */
            int few = 0, small = 0, more = 0, five = 0;
            for (uint64_t q = 0; q < 4000; q++) {
                fj_settings_t w; fj_draw_t e; fj_final_t f;
                fj_defaults(&w); w.seed = q * 7919; w.shared = q % 5 == 0; w.forbidden = q % 3 == 0; w.dup = q % 7 == 0; w.split = q % 4 == 0; w.last = (uint32_t)(q % 3); w.njobs = 4 + (uint32_t)(q % 3); w.cross = q % 6 == 0;
                fj_normal(&w);
                if (fj_draw(&w, &e)) continue;
                fj_final(&w, &e, &f);
                few += fj_jobs_count(f.there) < 5;
                const int a = fj_jobs_count(f.pool[0] & f.there), b = fj_jobs_count(f.pool[1] & f.there), l = fj_jobs_count(f.five & f.pool[0]), k = fj_jobs_count(f.five & f.pool[1]);
                small += a < 3 || b < 3;
                more += f.n > 0;
                if (f.five) five += fj_jobs_count(f.five) != 5 || f.five & ~f.there || (w.split ? l + k < 5 || l < 2 || k < 2 : l < 3 || k < 3);  /* not shared and nothing in common: 3 + 2 */
            }
            OK(!few && !small && more > 100 && !five, "from four jobs on: always five jobs, three for each side");
        }
        fj_defaults(&s); s.njobs = 2; fj_draw(&s, &d); { fj_final_t f; fj_final(&s, &d, &f); OK(!f.n && fj_jobs_count(f.there) <= 4, "one to three jobs were chosen on purpose: nothing further"); }
        fj_defaults(&s); s.last = 2; s.split = 1; { fj_settings_t a = s, b = s, c = s; a.shared = 1; b.rule = FJ_RULE_FIXED; c.njobs = 2; fj_normal(&a); fj_normal(&b); fj_normal(&c);
          OK(!a.last && !a.split && !b.last && !b.split && !c.last && c.split, "what the final part's options need"); }
        {   /* the lock */
            fj_settings_t w; fj_defaults(&w); w.last = FJ_LAST_CHOOSE; fj_lock_set(&w);
            int a = fj_lock_must_choose(); fj_lock_joined_set(1); int b = fj_lock_must_choose(); fj_lock_five_set(F); int c = fj_lock_must_choose(); uint32_t e = fj_lock_state(); fj_lock_joined_set(0);
            OK(!a && b && !c && e == (F | J) && !fj_lock_state() && fj_lock_five() == F, "asked once they have joined; an older save is not limited"); fj_lock_set(NULL);
        }
        {   /* the reference (fiesta_ref.py final()) gives the same for 3000 setups */
            uint64_t y = 5, g = FNV0;
            static const uint32_t set[4] = {FJ_ALL_JOBS, FJ_CLASSIC, FJ_MAGIC, FJ_NO_MAGIC};
            for (int i = 0; i < 3000; i++) {
                fj_settings_t w; fj_draw_t e; fj_final_t f; char k[FJ_CHECK_SIZE], t[120];
                fj_defaults(&w);
                w.seed = (uint64_t)below(&y, 1u << 20) << 20; w.seed |= below(&y, 1u << 20);
                w.njobs = 1 + below(&y, 6); w.jobs = set[below(&y, 4)]; w.shared = below(&y, 4) == 0; w.late = below(&y, 4) == 0; w.rule = below(&y, 4);
                w.dup = below(&y, 4) == 0; w.forbidden = below(&y, 2); w.cross = below(&y, 3) == 0; w.last = below(&y, 3); w.split = below(&y, 2);
                fj_normal(&w);
                if (fj_draw(&w, &e) || fj_check(&w, k)) { g = fnv(g, "-\n", 2); continue; }
                fj_final(&w, &e, &f);
                int n = snprintf(t, sizeof t, "%s %x %x ", k, f.pool[0], f.pool[1]);
                for (int q = 0; q < f.n; q++) n += snprintf(t + n, sizeof t - (size_t)n, q ? ",%d" : "%d", f.extra[q]);
                n += snprintf(t + n, sizeof t - (size_t)n, " %x %x\n", f.five, f.there);
                g = fnv(g, t, (size_t)n);
            }
            OK(g == GOLDEN_FINAL, "the final part as in the reference");
        }
        fj_defaults(&s); s.nodraw = 1; fj_draw(&s, &d); PT(C, 1, 5); OK(!p.wrong && RJ(FJ_LIGHT, 0, A, 1) == A, "no draw: no party rule");
        fj_defaults(&s); fj_draw(&s, &d);
    }
    {   /* presets */
        fj_settings_t p, t;
        char c[FJ_CODE_SIZE];
        fj_defaults(&p); p.seed = 9; p.preset = 3; p.chests = 1; p.foes = 1;
        fj_shuffle(&p, &t); fj_encode(&p, c);
        int a = strlen(c) == 24 + 4 && !fj_decode(c, &r) && r.preset == 3 && !r.chests && !r.foes && !t.preset && t.chests && t.boxes == 2 && t.prices == 2 && t.gear == 2 && t.foes == 2 && !t.order && !strcmp(fo_value(&p, FO_BOXES), "Any chest");
        p.nodraw = FJ_ANY_JOB; fj_shuffle(&p, &t); a = a && t.gear == 2;
        p.preset = 2; fj_shuffle(&p, &t); a = a && t.boxes == 1 && !strcmp(fo_value(&p, FO_BOXES), "Shuffled") && t.prices == 1 && t.abils == 1 && t.steals == 1 && !t.gear && !t.order;
        p.preset = 1; fj_shuffle(&p, &t); a = a && t.chests && t.shops && t.spells && !t.boxes && !t.prices && !t.foes && fj_shuffles(&p);
        p.preset = 0; p.nodraw = 0; p.njobs = 0; p.abils = 2; p.chests = 1; fj_shuffle(&p, &t);
        OK(a && !t.abils && t.chests, "presets: a short code, spelled out for the run; job options only where somebody gets a job");
    }
    {   /* limited saving: every value comes back from its code, it shuffles nothing, changes no draw, and a preset leaves it alone */
        fj_settings_t p, q, w; fj_draw_t e; char c[FJ_CODE_SIZE], o[FJ_CODE_SIZE]; int a = 1, n = 0;
        for (uint32_t sv = 0; sv <= 100; sv++) for (uint32_t qs = 0; qs <= 100; qs += sv % 7 ? 13 : 1) for (uint32_t f = 0; f < 16; f++) {
            fj_defaults(&p); p.seed = 9; p.saves = sv; p.quicksave = qs; p.savesper = f & 1; p.chapsave = f >> 1 & 1; p.restore = f >> 2 & 1; p.gameover = f >> 3;
            w = p; fj_normal(&w); n++;
            a = a && !fj_encode(&p, c) && !fj_decode(c, &q) && fj_same(&q, &w) && w.saves == sv && w.quicksave == qs && w.restore == p.restore;
            a = a && w.savesper == (sv > 1 ? p.savesper : 0) && w.chapsave == (sv ? p.chapsave : 0) && w.gameover == (sv || qs ? p.gameover : 0);
            a = a && fj_limits(&w) == (sv || qs || p.restore) && !fj_shuffles(&p) && fj_ready(&p) == (FJ_LIMITS_BUILT || !fj_limits(&w)) && strlen(c) == (fj_limits(&w) ? 24u + 4 : 14u + 4);
        }
        OK(a && n == 35248, "limited saving: every value has its code, and the rows another one switches off are standard");
        fj_defaults(&p); p.seed = 9; fj_draw(&p, &d); p.saves = 4; p.quicksave = 2; fj_draw(&p, &e); a = !memcmp(&d, &e, sizeof d);
        for (uint32_t k = 0; k < 4; k++) {
            fj_defaults(&p); p.seed = 9; p.preset = k; p.foes = 2; p.bosses = 1; w = p; fj_encode(&p, o);
            p.saves = 100; p.quicksave = 100; p.savesper = p.chapsave = p.restore = p.gameover = 1;
            fj_shuffle(&p, &q); a = a && q.saves == 100 && q.quicksave == 100 && q.gameover == 1 && fj_shuffles(&p) == 1;
            fj_shuffle(&w, &r); q.saves = q.quicksave = q.savesper = q.chapsave = q.restore = q.gameover = 0; a = a && fj_same(&q, &r);
            a = a && !fj_encode(&p, c) && !fj_decode(c, &q) && q.preset == k && q.saves == 100 && strcmp(c, o) && (k || strlen(c) == strlen(o));
        }
        p.saves = 101; a = a && fj_encode(&p, c) == -1; p.saves = 0; p.quicksave = 127; a = a && fj_encode(&p, c) == -1;
        OK(a, "limited saving: the same draw and the same shuffle, a preset keeps it, nothing above 99, no longer code beside shuffled enemies");
        fj_defaults(&s); fj_draw(&s, &d);
    }
    {   /* the Saving page: one press goes round, a held direction stops at the ends, after ten steps in fives; reasons and notes */
        fj_settings_t p; char z[300]; int a = 1;
#define V(o) fo_value(&p, o)
        for (int k = 0; k < 2; k++) {
            const int o = k ? FO_QUICKSAVE : FO_SAVES;
            fj_defaults(&p); a = a && fo_page(o) == FOP_SAVING && !strcmp(V(o), "Normal");
            a = a && fo_step(&p, o, 1, all_play) && !strcmp(V(o), k ? "Off" : "None") && fo_step(&p, o, 1, all_play) && !strcmp(V(o), k ? "1 time" : "1") && fo_step(&p, o, 1, all_play) && !strcmp(V(o), k ? "2 times" : "2");
            for (int i = 0; i < 5; i++) a = a && fo_step(&p, o, 2, all_play);
            a = a && !strcmp(V(o), k ? "7 times" : "7") && fo_step(&p, o, 5, all_play) && !strcmp(V(o), k ? "10 times" : "10") && fo_step(&p, o, 5, all_play) && !strcmp(V(o), k ? "15 times" : "15");
            int n = 0; while (fo_step(&p, o, 5, all_play)) n++;
            a = a && n == 17 && !strcmp(V(o), k ? "99 times" : "99") && !fo_step(&p, o, 2, all_play) && !fo_step(&p, o, 5, all_play);
            a = a && fo_step(&p, o, -5, all_play) && !strcmp(V(o), k ? "95 times" : "95"); n = 1; while (fo_step(&p, o, -5, all_play)) n++;
            a = a && n == 22 && !strcmp(V(o), "Normal") && !fo_step(&p, o, -2, all_play);  /* 95, 90 .. 5, 1, None, Normal */
            a = a && fo_step(&p, o, -1, all_play) && !strcmp(V(o), k ? "99 times" : "99") && fo_step(&p, o, 1, all_play) && !strcmp(V(o), "Normal");
        }
        OK(a, "Saving: Normal, None or Off, 1 to 99; held it stops at the ends, then moves in fives");
#undef V
        a = 1;
        for (uint32_t sv = 0; sv < 4; sv++) for (uint32_t qs = 0; qs < 4; qs++) for (uint32_t f = 0; f < 4; f++) {  /* a grey row is one fj_normal sets back, and the other way round */
            fj_settings_t q; fj_defaults(&p); p.saves = sv; p.quicksave = qs; p.chapsave = f & 1; p.gameover = f >> 1; p.savesper = 1;
            q = p; q.chapsave = q.gameover = 1; fj_normal(&q);
            a = a && !fo_grey(&p, FO_SAVES) && !fo_grey(&p, FO_QUICKSAVE) && !fo_grey(&p, FO_RESTORE) && (!fo_grey(&p, FO_SAVESPER)) == (int)q.savesper && (!fo_grey(&p, FO_CHAPSAVE)) == (int)q.chapsave && (!fo_grey(&p, FO_GAMEOVER)) == (int)q.gameover;
            const char *n = fo_note(&p, FO_GAMEOVER); const int none = sv == 1 && qs == 1 && !(f >> 1);
            a = a && (!n) == (!none) && (!n || !strcmp(n, f & 1 ? "Game Over ends this run." : "You can only go back to the end of a chapter."));
            fo_save_text(&p, z, sizeof z); fj_normal(&p); a = a && (!z[0]) == (!fj_limits(&p));
        }
        OK(a, "Saving: a row is grey where it does not count; the notes about Game Over");
        fj_defaults(&p); p.saves = 100; p.savesper = p.chapsave = p.restore = p.gameover = 1; p.quicksave = 100; fo_save_text(&p, z, sizeof z);
        a = !strcmp(z, "99 saves for the whole run, chapter saves count too, Quick Save loads 99 times, no save backups, Game Over: back to the last map");
        p.saves = 2; p.savesper = p.chapsave = p.restore = p.gameover = 0; p.quicksave = 2; fo_save_text(&p, z, sizeof z); a = a && !strcmp(z, "1 save for each chapter, Quick Save loads 1 time");
        OK(a, "Saving: the short text of a run");
    }
    {   /* Easier start: free only in an own mix with wild encounters; Chaos has it off, and there is one Chaos code for a seed */
        fj_settings_t p, t; char c[FJ_CODE_SIZE], o[FJ_CODE_SIZE], z[200]; int a = fo_shown(FO_EASYSTART, fj_ready);
        for (uint32_t k = 1; k < 4; k++) {
            fj_defaults(&p); p.seed = 9; p.preset = k; fj_encode(&p, c);
            const char *g = fo_grey(&p, FO_EASYSTART);
            a = a && g && !strcmp(g, fo_grey(&p, FO_CHESTS)) && !strcmp(fo_value(&p, FO_EASYSTART), k == 3 ? "Off" : "On") && !fo_step(&p, FO_EASYSTART, 1, fj_ready) && !p.hardstart && fj_ready(&p);
            a = a && !strncmp(fo_help(&p, FO_EASYSTART), k == 3 ? "Off:" : "On:", 3);
            p.hardstart = 1; fj_encode(&p, o); fj_shuffle(&p, &t); fo_shuffle_text(&p, z, sizeof z);
            a = a && !strcmp(c, o) && !fj_decode(o, &r) && !r.hardstart && r.preset == k && t.hardstart == (k == 3) && !strcmp(z, k == 1 ? "Light preset" : k == 2 ? "Balanced preset" : "Chaos preset");
        }
        a = a && fj_decode("FFD-7800-0002-MPFZ-ZW18-0000-0000-1MR6", &r) == -2;  /* the second kind of Chaos code of the test builds before v0.9.0 */
        OK(a, "Easier start: a preset decides it, Chaos has it off, one code");
        for (uint32_t k = 0; k < 3; k++) {  /* own mix without / with shuffled / with wild encounters */
            fj_defaults(&p); p.seed = 9; p.chests = 1; p.foes = k;
            fj_encode(&p, c); p.hardstart = 1; fj_encode(&p, o);
            const int same = !strcmp(c, o), wild = k == 2;
            a = a && same == !wild && (wild ? !fo_grey(&p, FO_EASYSTART) : fo_grey(&p, FO_EASYSTART) && !strcmp(fo_grey(&p, FO_EASYSTART), "Only with Random encounters on Wild.") && !strcmp(fo_value(&p, FO_EASYSTART), "On") && !fo_step(&p, FO_EASYSTART, 1, fj_ready));
        }
        OK(a, "Easier start: without wild encounters grey, standard, and the same code");
    }
    {   /* bosses: four values, each its own code and help */
        fj_settings_t p; char c[4][FJ_CODE_SIZE], z[300]; int a = 1;
        for (uint32_t v = 0; v < 4; v++) {
            fj_defaults(&p); p.seed = 9; p.bosses = v; p.chests = 1;
            a = a && !fj_encode(&p, c[v]) && !fj_decode(c[v], &r) && r.bosses == v && fj_ready(&r) && fo_help(&p, FO_BOSSES)[0];
            for (uint32_t u = 0; u < v; u++) a = a && strcmp(c[u], c[v]);
        }
        fo_shuffle_text(&p, z, sizeof z);
        a = a && !strcmp(z, "chests, bosses (wild)");
        for (uint32_t v = 0; v < 6; v++) {  /* chaos has them wild and the jobs in another order, that one only without a job draw; the others leave both alone */
            fj_settings_t t;
            p.preset = 1 + v % 3; p.nodraw = v / 3;
            fj_shuffle(&p, &t);
            a = a && t.bosses == (v % 3 == 2 ? 3u : 0u) && t.order == (v == 5 ? 1u : 0u) && fj_ready(&p);
        }
        p.preset = 3; p.nodraw = 0;
        a = a && fo_grey(&p, FO_ORDER) && strstr(fo_grey(&p, FO_ORDER), "Not with a job draw") && !strcmp(fo_value(&p, FO_BOSSES), "Wild");
        OK(a, "bosses: standard, shuffled, wide, wild; chaos: wild, and the order of the jobs without a draw");
    }
    {   /* Jobless only, own choice */
        fj_settings_t w, q; char c[FJ_CODE_SIZE], k[FJ_CHECK_SIZE]; const uint32_t C = 0x7fffe;
        fj_defaults(&w); w.seed = 77; w.njobs = 0; w.shared = 1; w.rule = FJ_RULE_NEWEST; fj_encode(&w, c); int ok = !fj_decode(c, &q) && !q.njobs && !q.shared && !q.seed && q.rule == FJ_RULE_ANY && !fj_validate(&q) && !fj_check(&q, k) && fj_ready(&q);
        fj_draw(&q, &d); OK(ok && !d.n && fj_rule_jobs(&q, &d, FJ_LIGHT, 0, C, 0) == 2 && fj_rule_jobs(&q, &d, FJ_DARK, 4, C, FJ_JOINED | FJ_FINAL) == 2, "Jobless only: nobody ever gets a job");
        fj_defaults(&w); w.seed = 77; w.nodraw = FJ_OWN_CHOICE; w.jobs = 1u << 3; w.njobs = 6; w.last = 2; fj_encode(&w, c); ok = !fj_decode(c, &q) && q.nodraw == FJ_OWN_CHOICE && q.jobs == 1u << 3 && q.njobs == 4 && !q.last && !q.seed && !fj_check(&q, k);
        fj_draw(&q, &d); OK(ok && fj_rule_jobs(&q, &d, FJ_LIGHT, 0, C, 0) == 1u << 5 && fj_rule_jobs(&q, &d, FJ_DARK, 5, C, FJ_JOINED) == 1u << 5 && fj_rule_jobs(&q, &d, FJ_LIGHT, 0, 2, 0) == 2, "own choice: only White Mages, to the end; Jobless before the story gives the job");
        q.jobs = 1u << 3 | 1u << 7 | 1u << 8; OK(fj_rule_jobs(&q, &d, FJ_LIGHT, 0, C, 0) == (1u << 5 | 1u << 9) && fj_rule_jobs(&q, &d, FJ_DARK, 4, C, 0) == (1u << 5 | 1u << 10), "own choice: a side's job stays with its side");
        q.cross = 1; OK(fj_rule_jobs(&q, &d, FJ_LIGHT, 0, C, 0) == (1u << 5 | 1u << 9 | 1u << 10), "own choice with jobs from both sides");
        q.cross = 0; q.jobs = FJ_ALL_JOBS; fj_normal(&q); int a = q.nodraw == FJ_ANY_JOB; q.nodraw = FJ_OWN_CHOICE; q.jobs = 0; OK(a && fj_encode(&q, c) == -1 && !strcmp(fj_validate(&q), "Pick at least one job."), "every job picked = no draw; none picked stops the start");
        fj_defaults(&w); fo_step(&w, FO_DRAW, -1, all_play); int b = fo_picks(&w, FO_SET) && !strcmp(fo_value(&w, FO_SET), "6 picked") && fo_grey(&w, FO_NJOBS) && !fo_grey(&w, FO_RULE) && !fo_grey(&w, FO_JOBLESS) && fo_grey(&w, FO_SHARE);
        fo_step(&w, FO_DRAW, 1, all_play); OK(b && !w.nodraw && w.jobs == FJ_ALL_JOBS, "own choice on the options page, and back");
        fj_defaults(&s); fj_draw(&s, &d);
    }
    {   /* Any chest: only with Chests on Shuffled. Without, a second line says so, and Left / Right never stops on it */
        fj_settings_t w; int a = 1; const char *n;
        for (int d = -1; d < 2; d += 2) {
            fj_defaults(&w); w.seed = 9; w.nodraw = FJ_ANY_JOB;
            for (int i = 0; i < 4; i++) a = a && fo_step(&w, FO_BOXES, d, fj_ready) && !strcmp(fo_value(&w, FO_BOXES), i & 1 ? "Standard" : "Shuffled");
            a = a && !fo_grey(&w, FO_BOXES) && (n = fo_note(&w, FO_BOXES)) && strstr(n, "needs Chests on Shuffled");
        }
        w.chests = 1; w.boxes = 1; a = a && !fo_note(&w, FO_BOXES) && fo_step(&w, FO_BOXES, 1, fj_ready) && !strcmp(fo_value(&w, FO_BOXES), "Any chest") && strstr(fo_help(&w, FO_BOXES), "normal chests");
        a = a && fo_step(&w, FO_CHESTS, 1, fj_ready) && !strcmp(fo_value(&w, FO_BOXES), "Shuffled") && fo_step(&w, FO_CHESTS, 1, fj_ready) && !strcmp(fo_value(&w, FO_BOXES), "Any chest");  /* (comes back) */
        w.preset = 1; a = a && !fo_note(&w, FO_BOXES) && fo_grey(&w, FO_BOXES);
        OK(a, "Any chest: skipped and explained while Chests is on Standard, back with it");
    }
    {   /* the texts: every option at every value, with and without the draw, under every preset, 0 to 6 jobs */
        int empty = 0, wide = 0, other = 0, longest = 0, more = 0; const char *bad = "";
        for (int pre = 0; pre < 4; pre++) for (int dr = 0; dr < 3; dr++) for (int nj = 0; nj < 7; nj++) for (int o = 0; o < FO_COUNT; o++) {
            fj_settings_t w; fj_defaults(&w); w.preset = (uint32_t)pre; w.nodraw = (uint32_t)dr; w.njobs = (uint32_t)nj;
            if (dr == FJ_OWN_CHOICE) w.jobs = 3;
            for (int v = 0; v < 10; v++) {
                const char *h = fo_help(&w, o), *g = fo_grey(&w, o), *is = fo_value(&w, o);
                if (!h || !h[0] || (g && !g[0])) { empty++; bad = fo_name(o); continue; }
                if ((int)strlen(h) > longest) longest = (int)strlen(h);
                for (int k = 0; k < 3; k++) {  /* one line of the page has room for these many letters in every font and window (a pixel font only has whole sizes: 1080 units wide, measured) */
                    const char *l = k == 0 ? h : k == 1 ? g : fo_note(&w, o);
                    if (l && (int)strlen(l) > 62) { wide++; if (wide < 9) printf("  %d letters: %s\n", (int)strlen(l), l); }
                }
                if (g && !strcmp(g, h)) { other++; bad = fo_name(o); }  /* the reason comes from fo_grey only */
                if ((o == FO_PRESET || o == FO_EASYSTART || (o == FO_BOSSES && w.bosses) || o == FO_SHARE || o == FO_DRAW) && (strncmp(h, is, strlen(is)) || h[strlen(is)] != ':')) { other++; bad = fo_name(o); }
                if (!fo_step(&w, o, 1, all_play)) break;
            }
        }
        for (int o = 0; o < FO_COUNT; o++) {  /* "More info": a short line, bullets of at most 60 letters, one example as the last line */
            int line = 0, bullets = 0, examples = 0, wrong = 0;
            for (const char *m = fo_more(o); m && *m; line++) {
                const char *e = strchr(m, '\n'); size_t len = e ? (size_t)(e - m) : strlen(m), letters = 0;
                for (size_t i = 0; i < len; i++) letters += ((uint8_t)m[i] & 0xc0) != 0x80;
                const int bullet = !strncmp(m, "\xe2\x80\xa2 ", 4), example = !strncmp(m, "Example: ", 9);
                bullets += bullet; examples += example;
                wrong += !len || letters > (size_t)(bullet ? 60 : 110) || (!line && (bullet || example)) || (line && !bullet && !example) || (example && e);
                m += len + (e != NULL);
            }
            if (wrong || !bullets || examples != 1) { more++; printf("More info of %s: %d wrong lines, %d bullets, %d examples\n", fo_name(o), wrong, bullets, examples); }
        }
        if (empty || other || more) printf("texts: empty %d, of something else %d (%s), more %d, longest %d\n", empty, other, bad, more, longest);
        OK(!empty && !other, "a help line for every option and value, never only the reason why it is grey");
        OK(!wide, "every line of help, reason and note fits the page (62 letters)");
        OK(!more, "\"More info\" for every option: a short line, short bullets, one example");
    }
    {   /* the lock: all three bytes, the upper four bits, guests, off */
        uint8_t m[0x40] = {0}, b[3] = {0xfe, 0x03, 0xa0};
        m[0x32] = 2; m[0x34] = 3;
        int off = fj_lock_mask(b, m), on = fj_lock_set(&s), dark = fj_lock_mask(b, m), dv = b[0] == 0x08 && b[1] == 0 && b[2] == 0xa0;
        uint8_t g[3] = {0xfe, 0x03, 0xa0}; m[0x30] = 8;
        int guest = fj_lock_mask(g, m);
        OK(!off && on == 1 && dark && dv && !guest && g[0] == 0xfe && g[1] == 3 && fj_lock_set(NULL) == 0 && !fj_lock_on(), "the lock's three bytes");
        s.cross = 1; int c0 = fj_lock_cross(); fj_lock_set(&s); int c1 = fj_lock_cross(); s.cross = 0; fj_lock_set(&s);
        OK(!c0 && c1 && !fj_lock_cross(), "side 3 only in a run with jobs from both sides");
    }
    {   /* EXP, Gil and AP above 4x (rewardrate.h): the steps 9 .. 14, in the four bits each of them always had */
        fj_settings_t p, q;
        char c[FJ_CODE_SIZE], d[FJ_CODE_SIZE];
        int a = 1, b = 1;
        static const char *const word[] = {"Off", "0.5x", "1x", "1.5x", "2x", "2.5x", "3x", "3.5x", "4x", "5x", "6x", "8x", "10x", "12x", "16x"};
        for (int w = 0; w < 3; w++) for (uint32_t i = 0; i < 16; i++) {
            fj_defaults(&p); p.seed = 9; p.encounters = 8;
            uint32_t *f = w == 0 ? &p.exp : w == 1 ? &p.gil : &p.ap;
            *f = i;
            if (i == 15) { a = a && fj_encode(&p, c) == -1; continue; }
            a = a && !fj_encode(&p, c) && !fj_decode(c, &q) && fj_same(&p, &q) && !fj_encode(&q, d) && !strcmp(c, d) && strlen(c) < 40;
            b = b && !strcmp(fo_value(&p, w == 0 ? FO_EXP : w == 1 ? FO_GIL : FO_AP), word[i]);
        }
        OK(a, "EXP, Gil, AP: all 15 steps come back from their codes, a 16th is refused");
        OK(b, "EXP, Gil, AP: their words");
        fj_defaults(&p); p.encounters = 9;
        OK(fj_encode(&p, c) == -1, "encounters stay at 4x");
    }
    {   /* the drop and steal rates (lootrate.h): in bits that were always 0, so a code without them is the same as before */
        fj_settings_t p, q; char c[FJ_CODE_SIZE], o[FJ_CODE_SIZE], k[FJ_CHECK_SIZE], k0[FJ_CHECK_SIZE]; fj_draw_t d, e; int a = 1, b = 1;
        fj_defaults(&p); p.seed = 9; fj_encode(&p, o); fj_check(&p, k0); fj_draw(&p, &d);
        for (uint32_t i = 0; i < 13; i++) for (uint32_t j = 0; j < 13; j++) {
            fj_defaults(&p); p.seed = 9; fj_droprate_set(&p, i); p.stealrate = j;
            a = a && !fj_encode(&p, c) && !fj_decode(c, &q) && fj_droprate(&q) == i && q.stealrate == j && fj_same(&p, &q) && (!strcmp(c, o)) == (!i && !j);
            fj_check(&p, k); fj_draw(&p, &e);
            b = b && !memcmp(&d, &e, sizeof d) && (!strcmp(k, k0)) == (!i && !j);
        }
        OK(a, "drop and steal rate: all 169 come back from their codes, 1x and 1x is the old code");
        OK(b, "and they draw the same jobs, but the check text tells them apart");
        fj_defaults(&p); fj_droprate_set(&p, 13); a = fj_encode(&p, c) == -1; fj_droprate_set(&p, 0); p.stealrate = 13; a = a && fj_encode(&p, c) == -1;
        for (uint32_t i = 13; i < 16; i++) for (int w = 0; w < 2; w++) {  /* whole codes with a right checksum: to this version they are from a newer one, and nothing is written */
            fj_defaults(&p); if (w) p.stealrate = i; else fj_droprate_set(&p, i);
            bits_t r = {{0}, 0}; put_bits(&r, w ? 0x38 : 0x34, 8); put_bits(&r, 9, 40);
#define X(bits, name, std, max) put_bits(&r, p.name, bits);
            if (w) { FJ_JOB_FIELDS(X) } else { FJ_RULE_FIELDS(X) }
#undef X
            char z[FJ_CODE_SIZE]; raw(&r, z); memset(&q, 0xa5, sizeof q); e = (fj_draw_t){0}; fj_settings_t q0 = q;
            a = a && fj_encode(&p, c) == -1 && fj_decode(z, &q) == -2 && !memcmp(&q, &q0, sizeof q);
        }
        for (uint32_t i = 7; i < 9; i++) for (uint32_t f = 0; f < 2; f++) {  /* the drop rate's top bit sits beside "Enemies follow your level" */
            fj_defaults(&p); p.seed = 9; p.follow = f; fj_droprate_set(&p, i);
            b = b && !fj_encode(&p, c) && !fj_decode(c, &q) && q.follow == f && fj_droprate(&q) == i;
        }
        OK(b, "drop rate 2.75x and 3x beside \"Enemies follow your level\", on and off");
        OK(a && fo_shown(FO_DROPRATE, fj_ready) && fo_shown(FO_STEALRATE, fj_ready), "other numbers are refused, both rows are shown");
    }
    {   /* job points in a run: top levels, the story's points, moving, extra ones */
        fj_settings_t p, q; char c[FJ_CODE_SIZE], o[FJ_CODE_SIZE]; fj_draw_t e; uint8_t top[JP_JOBS]; uint64_t y = 5;
        int a = 1, longest = 0;
        fj_defaults(&p); p.seed = 9; fj_encode(&p, o); p.movejp = 1; a = a && !fj_encode(&p, c) && strlen(c) == strlen(o) + 10 && !fj_decode(c, &q) && q.movejp && !q.tops && c[4] == '6';
        p.top[3] = 7; fj_encode(&p, o); a = a && !strcmp(o, c);  /* (own levels count only with tops 2) */
        OK(a, "one option of job points: eight letters more, form 3");
        a = 1;
        for (int i = 0; i < 200000; i++) {  /* every number of 75 bits comes back */
            fj_defaults(&p); p.seed = 9; p.tops = FJ_TOPS_OWN;
            for (int k = 0; k < 17; k++) p.top[k] = i < 17 ? (k == i ? 0 : 20) : i < 34 ? (k == i - 17 ? 20 : 0) : (uint8_t)below(&y, 21);
            if (i & 1) { p.exp = 8; p.chests = 1; p.saves = 100; p.late = 1; }
            if (fj_encode(&p, c) || fj_decode(c, &q) || memcmp(q.top, p.top, 17) || q.tops != FJ_TOPS_OWN || c[4] != ((i & 1) ? '9' : '8')) { a = 0; break; }
            int n = 0; for (const char *z = c + 3; *z; z++) n += *z != '-';
            if (n > longest) longest = n;
        }
        OK(a && longest == FJ_CODE_CHARS, "own top levels: the same after the code, 60 letters at most");
        long acc = 0, tried = 0;
        for (int i = 4; c[i]; i++) for (int k = 0; k < 32 && c[i] != '-'; k++) if (k_a32[k] != c[i]) { strcpy(o, c); o[i] = k_a32[k]; acc += fj_decode(o, &q) != -1; tried++; }
        OK(!acc && tried == 60 * 31, "every wrong letter of the longest code is noticed");
        p.top[0] = 21; a = fj_encode(&p, c) == -1; memset(p.top, 20, 17); fj_normal(&p); a = a && !p.tops;
        fj_defaults(&p); p.njobs = 0; p.tops = 1; p.story = JP_STORY_2X; p.movejp = p.extrajp = 1; fj_normal(&p); a = a && !p.tops && !p.story && !p.movejp && !p.extrajp;
        fj_defaults(&p); p.seed = 3; p.nodraw = FJ_ANY_JOB; p.story = JP_STORY_2X; q = p; fj_normal(&q); a = a && !q.seed;
        p.story = JP_STORY_RANDOM; q = p; fj_normal(&q); a = a && q.seed == 3; p.story = 0; p.tops = 1; q = p; fj_normal(&q); a = a && q.seed == 3;
        OK(a, "over 20 refused; all 20 = the standard; nobody has a job: nothing; the seed stays only where it is used");
        int first = 0, best = 0, few = 0, n = 0, seen[21] = {0}; uint64_t th = FNV0;
        for (int i = 0; i < 100000; i++) {
            fj_defaults(&p); p.seed = (uint64_t)i * 7919 + 1; p.tops = FJ_TOPS_SHUFFLED; p.njobs = 1 + (uint32_t)i % 6; p.shared = i / 6 % 2; p.dup = i / 12 % 2; p.cross = i / 24 % 2; p.late = i / 48 % 2;
            if (i % 5 == 4) { p.nodraw = FJ_ANY_JOB; p.shared = p.dup = p.late = 0; }
            fj_normal(&p);
            if (fj_draw(&p, &e)) continue;
            n++; fj_tops(&p, &e, top); th = fnv(th, top, sizeof top);
            for (int side = 0; side < 2; side++) {
                int m = 0, t20 = 0;
                for (int k = 0; k < e.n; k++) if (top[e.job[side][k]] > m) m = top[e.job[side][k]];
                for (int j = 2; j <= 18; j++) t20 += top[j] == 20 && (p.cross || j <= 8 || (j & 1) != side);
                if (e.n) { first += top[e.job[side][0]] < 10; best += m != 20; } else few += t20 < 4;
            }
            for (int j = 2; j <= 18; j++) seen[top[j]]++;
            if (top[0] != 20 || top[1] != 20 || top[19] != 20) few++;
        }
        OK(n > 90000 && !first && !best && !few && seen[3] && seen[5] && seen[8] && seen[12] && seen[15] && !seen[4], "shuffled tops: the first job 10 or more, one job 20, without a draw four jobs 20");
        printf("tops %016llx\n", (unsigned long long)th);
        OK(th == TOPS_GOLDEN, "shuffled tops as ever (never change them: they are what a code means)");
        fj_defaults(&p); p.seed = 9; p.tops = FJ_TOPS_OWN; memset(p.top, 10, 17); a = fj_low(&p); p.tops = FJ_TOPS_SHUFFLED; a = a && !fj_low(&p); p.tops = 0; a = a && !fj_low(&p);
        fj_defaults(&p); p.seed = 9; p.tops = FJ_TOPS_OWN; memset(p.top, 10, 17); fj_draw(&p, &e); p.top[e.job[0][0] - 2] = 11; p.top[e.job[1][0] - 2] = 11; a = a && !fj_low(&p);
        OK(a, "the hint: only where a side has no job past 10");
    }
    printf("%s\n", g_fail ? "FAILED" : "all passed");
    options();
    return g_fail;
}
