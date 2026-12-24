/* Unit test of src/host/runfile.c, a run as a file (tools/ci/host-checks.sh runs it): there and back, cut off at every length, every byte changed,
 * and made-up texts with a right sum. No game data.
 *   cc -O1 -g -fsanitize=address,undefined -Wall -Werror -o runfile-test tools/win/runfile-test.c && ./runfile-test [ROUNDS] */
#include "../../src/host/runfile.c"

static int g_fail;
#define OK(c, name) do { if (c) printf("PASS %s\n", name); else { printf("FAIL %s\n", name); g_fail = 1; } } while (0)
static unsigned g_r = 12345;
static unsigned rnd(void) { g_r = g_r * 1103515245u + 12345u; return g_r >> 16 & 0x7fff; }
static int parse(const unsigned char *b, size_t n, datadir_run_t *r, const unsigned char **s) {  /* in a block of exactly n bytes: the address checker sees a read past it */
    static unsigned char *held;
    free(held);
    held = malloc(n ? n : 1);
    memcpy(held, b, n);
    return runfile_parse(held, n, r, s);
}
static size_t with_sum(const char *body, size_t n, unsigned char *out) {  /* any text behind a right sum */
    memcpy(out + SUM_END, body, n);
    char top[SUM_END + 1];
    snprintf(top, sizeof top, MAGIC "1\nsum=%016llx\n", sum(out + SUM_END, n));
    memcpy(out, top, SUM_END);
    return n + SUM_END;
}
int main(int argc, char **argv) {
    static unsigned char save[RUNFILE_SAVE], b[RUNFILE_MAX + 64], c[RUNFILE_MAX + 64];
    const int rounds = argc > 1 ? atoi(argv[1]) : 20000;
    for (size_t i = 0; i < sizeof save; i++) save[i] = (unsigned char)(i * 7 + (i >> 8));
    datadir_run_t r = {.code = "FFD-ABCD-EF12-3456", .created = "2026-12-23 13:05", .imported = "2026-12-24 01:02", .final = 1, .five = 1u << 2 | 1u << 5 | 1u << 9 | 1u << 17 | 1u << 18,
                       .shuffle = 0x0123456789abcdefull}, q;
    const unsigned char *s;
    size_t n = runfile_pack(&r, "1.2.0", save, b);
    OK(n > RUNFILE_SAVE && n <= RUNFILE_MAX, "a run with a save fits");
    OK(parse(b, n, &q, &s) == RUNFILE_OK && s && !memcmp(s, save, sizeof save), "the save comes back byte for byte");
    OK(!strcmp(q.code, r.code) && !strcmp(q.created, r.created) && q.final == 1 && q.five == r.five && q.shuffle == r.shuffle && !q.imported[0] && !q.id[0], "every field comes back, nothing of this computer");
    char t[512];
    run_text(&r, t, sizeof t);
    datadir_run_t u = {0};
    for (char *l = strtok(t, "\n"); l; l = strtok(NULL, "\n")) run_text_line(l, &u);
    OK(!memcmp(&u, &r, sizeof u), "run.txt there and back");
    size_t n0 = runfile_pack(&r, "1.1.3", NULL, c);
    OK(n0 && n0 < RUNFILE_HEAD && parse(c, n0, &q, &s) == RUNFILE_OK && !s, "a run without a save");
    int bad = 0;
    for (size_t i = 0; i < n0; i++) bad += parse(c, i, &q, &s) == RUNFILE_OK;
    for (size_t i = 0; i < n; i += i < 2048 || i > n - 2048 ? 1 : 997) bad += parse(b, i, &q, &s) == RUNFILE_OK;
    OK(!bad, "cut off anywhere: refused");
    for (size_t i = 0; i < n; i += i < 2048 || i > n - 2048 ? 1 : 997) { b[i] ^= 1 << (i & 7); bad += parse(b, n, &q, &s) == RUNFILE_OK; b[i] ^= 1 << (i & 7); }
    OK(!bad, "one bit changed anywhere: refused");
    b[n] = 0;
    OK(parse(b, n + 1, &q, &s) != RUNFILE_OK, "one byte more: refused");
    OK(parse((const unsigned char *)"FFD-RUN 2\nanything", 18, &q, &s) == RUNFILE_NEWER && parse((const unsigned char *)"FFD-RUN 12\nx", 12, &q, &s) == RUNFILE_NEWER, "a newer format says so");
    OK(parse((const unsigned char *)"PK\3\4 zip", 8, &q, &s) == RUNFILE_NO_RUN && parse(save, sizeof save, &q, &s) == RUNFILE_NO_RUN && parse(b, 0, &q, &s) == RUNFILE_NO_RUN, "another file is no run");
    static const struct { const char *t; int want; const char *name; } k[] = {
        {"code=X\nsave=0\n\n", RUNFILE_OK, "the least a file needs"},
        {"code=X\n\n", RUNFILE_DAMAGED, "no save= line"},
        {"save=0\n\n", RUNFILE_DAMAGED, "no code"},
        {"code=X\nsave=0\nsave=0\n\n", RUNFILE_DAMAGED, "save= twice"},
        {"code=X\nsave=260000\n\n", RUNFILE_DAMAGED, "a save announced, none there"},
        {"code=X\nsave=-1\n\n", RUNFILE_DAMAGED, "a wrong size"},
        {"code=X\nsave=0\n\nmore", RUNFILE_DAMAGED, "bytes after the end"},
        {"code=X\nsave=0\n", RUNFILE_DAMAGED, "no end of the text"},
        {"code=X\nnew=1\nid=../../x\nsave=0\n\n", RUNFILE_OK, "unknown keys are left out"},
    };
    for (size_t i = 0; i < sizeof k / sizeof *k; i++) OK(parse(c, with_sum(k[i].t, strlen(k[i].t), c), &q, &s) == k[i].want && !q.id[0], k[i].name);
    static const char odd[] = "code=X\ncreated=<b>../../etc\nfive=2,3,4,5,6,7,99\nshuffle=zz\nsave=0\n\n";
    OK(parse(c, with_sum(odd, sizeof odd - 1, c), &q, &s) == RUNFILE_OK && !q.created[0] && !q.five && !q.shuffle, "a date, jobs or a shuffle that is none is left out");
    static const char *const piece[] = {"code=", "created=", "final=", "five=", "shuffle=", "save=", "0", "260000", "\n", "\n\n", ",", "=", "2,3,4,5,6", "99999999999999999999", "-1", "2026-12-23 13:05", "0123456789abcdef", "imported=", "\r", "FFD-ABCD"};
    int okay = 0;
    for (int i = 0; i < rounds; i++) {  /* texts put together at random, behind a right sum: any answer, but no bad read or write (the address checker) */
        char m[RUNFILE_HEAD + 400];
        size_t L = 0;
        for (int w = 1 + (int)(rnd() % 60); w > 0; w--) {
            if (rnd() % 5 == 0) { for (unsigned z = rnd() % 200; z > 0 && L < sizeof m; z--) m[L++] = (char)rnd(); continue; }
            const char *p = piece[rnd() % (sizeof piece / sizeof *piece)];
            const size_t a = strlen(p);
            if (L + a < sizeof m) { memcpy(m + L, p, a); L += a; }
        }
        if (i & 1) {  /* or a good text with a few bytes changed */
            L = (size_t)snprintf(m, sizeof m, "game=1.2.0\ncode=FFD-ABCD\ncreated=2026-12-23 13:05\nfinal=1\nfive=2,5,9,17,18\nshuffle=0123456789abcdef\nsave=0\n\n");
            for (int w = (int)(rnd() % 5); w > 0; w--) m[rnd() % L] = rnd() % 3 ? (char)rnd() : piece[rnd() % (sizeof piece / sizeof *piece)][0];
        }
        const int e = parse(c, with_sum(m, L, c), &q, &s);
        okay += e == RUNFILE_OK;
        if (e == RUNFILE_OK && (strlen(q.code) >= sizeof q.code || (q.created[0] && !stamp_ok(q.created)))) g_fail = 1;
    }
    OK(!g_fail, "made-up texts");
    char name[80];
    runfile_name(&r, "Job-Fiesta", "2026-12-23", name, sizeof name);
    OK(!strcmp(name, "FFD-run-Job-Fiesta-ABCD-2026-12-23.ffdrun"), "the file's name");
    fprintf(stderr, "%d of %d made-up texts were whole\n", okay, rounds);
    return g_fail;
}
