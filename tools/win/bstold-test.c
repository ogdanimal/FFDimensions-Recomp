/* Test of what the flags of a save prove to have been met (src/runtime/bstold.c), on made-up flags, no game data. tools/ci/host-checks.sh runs it.
 *   cc -O1 -Wall -Werror -o bstold-test tools/win/bstold-test.c && ./bstold-test          (with -fsanitize=address,undefined: no report) */
#include <stdio.h>
#include <string.h>
#include "../../src/runtime/bstold.c"

enum { N = sizeof k_proof / sizeof *k_proof, RECS = 1024 };
static int g_bad, g_hit[RECS], g_won[RECS], g_out;
static uint8_t g_on[5][6][512];  /* kind, group, flag */
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); g_bad += !ok; }
static int flag(void *u, int kind, int group, int id) {
    (void)u;
    if (kind < 1 || kind > 4 || group < 0 || group > 5 || id < 0 || id >= (kind == 2 ? 96 : kind == 4 ? 32 : 512)) { g_out++; return 0; }  /* asked for one that no save has */
    return g_on[kind][group][id];
}
static void found(void *u, int rec, int beaten) { ++*(int *)u; if (rec > 0 && rec < RECS) { g_hit[rec]++; g_won[rec] |= beaten; } else g_out++; }
static int read_it(void) { int k = 0; memset(g_hit, 0, sizeof g_hit); memset(g_won, 0, sizeof g_won); const int r = bo_read(flag, found, &k); return r == k ? k : -1; }
static int same(int a, int b) { return k_proof[a].group == k_proof[b].group && k_proof[a].kind == k_proof[b].kind && k_proof[a].flag == k_proof[b].flag; }

int main(void) {
    int ok = 1, twice = 0, order = 1, stray = 0, all = 0, n = 0;
    static int seen[RECS];
    check(!read_it() && !g_out, "no flag: nobody; and only flags are asked for that a save has");
    for (int i = 0; i < N; i++) {
        ok &= k_proof[i].rec > 0 && k_proof[i].rec < RECS && k_proof[i].beaten < 2;
        for (int k = 0; k < i; k++) twice += same(i, k) && k_proof[k].rec == k_proof[i].rec;
        all += !seen[k_proof[i].rec % RECS]++;
    }
    check(ok && !twice, "every line of the list has a number that can be, none is there twice");
    for (int i = 0; i < N; i++) {  /* each flag alone: its monsters and no other */
        uint8_t *on = &g_on[k_proof[i].kind][k_proof[i].group][k_proof[i].flag];
        int want = 0;
        *on = 1;
        const int got = read_it();
        for (int k = 0; k < N; k++) if (same(i, k)) { want++; order &= g_hit[k_proof[k].rec] == 1 && g_won[k_proof[k].rec] == k_proof[k].beaten; }
        order &= want == got;
        *on = 0;
    }
    check(order, "each flag alone: exactly its monsters, beaten where it says so");
    for (int kind = 1; kind <= 4; kind++) for (int g = 0; g < 6; g++) for (int f = 0; f < (kind == 2 ? 96 : kind == 4 ? 32 : 512); f++) {
        int mine = 0;
        for (int k = 0; k < N; k++) mine += k_proof[k].group == g && k_proof[k].kind == kind && k_proof[k].flag == f;
        g_on[kind][g][f] = 1;
        stray += read_it() != mine;
        g_on[kind][g][f] = 0;
    }
    check(!stray, "every other flag: nobody");
    memset(g_on, 1, sizeof g_on);
    const int got = read_it();
    for (int r = 0; r < RECS; r++) n += g_hit[r] > 0;
    check(got == N && n == all, "all flags: the whole list");
    check(g_hit[44] && !g_won[44], "44 can run off: met, not beaten");
    check(!g_out, "no number outside");
    printf("%d lines, %d monsters\n%s\n", (int)N, all, g_bad ? "FAILED" : "all passed");
    return g_bad != 0;
}
