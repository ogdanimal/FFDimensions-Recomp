/* Unit test of src/runtime/overlay.c (tools/ci/host-checks.sh runs it): reads split at every byte, a file that differs, no game data.
 *   cc -O1 -Wall -Werror -o overlay-test tools/win/overlay-test.c && ./overlay-test */
#define fnv rando_fnv  /* two files in one: names they both have */
#define below rando_below
#define fits rando_fits
#include "../../src/runtime/rando.c"
#undef fnv
#undef below
#undef fits
#include "../../src/runtime/fourjob.c"
#include "../../src/runtime/jobtext.c"
int sl_on(void) { return 0; }  /* (savelimit.c has its own test; here no run has limited saving) */
#include "../../src/runtime/overlay.c"
#include <setjmp.h>

static jmp_buf g_out;
static volatile int g_said, g_fail;
void rt_error_exit(const char *title, const char *fmt, ...) { (void)title; (void)fmt; g_said++; longjmp(g_out, 1); }
void rt_log(const char *fmt, ...) { (void)fmt; }
void *ffobb_open(const char *path) { (void)path; return NULL; }
uint8_t *ffobb_read(void *h, const char *name, size_t *len) { (void)h; (void)name; (void)len; return NULL; }
int langpack_active(void) { return 0; }  /* jobtext.c asks for the language pack: none here */
uint8_t *langpack_patch(const uint8_t *t, size_t limit, int per, int nlang, int lang, size_t *out_len) {
    (void)t; (void)limit; (void)per; (void)nlang; (void)lang; (void)out_len;
    return NULL;
}
int ffobb_find(void *h, const char *name, int64_t *at, size_t *len) { (void)h; (void)name; (void)at; (void)len; return -1; }
void ffobb_close(void *h) { (void)h; }
#define OK(c, name) do { if (c) printf("PASS %s\n", name); else { printf("FAIL %s\n", name); g_fail = 1; } } while (0)

int main(void) {
    enum { N = 200 };
    static change_t ch[4] = {{.at = 1010, .len = 2}, {.at = 1012, .len = 4}, {.at = 1100, .len = 1}, {.at = 1196, .len = 4}};  /* two side by side, one at the end */
    uint8_t file[N], want[N], got[N];
    for (int i = 0; i < N; i++) want[i] = file[i] = (uint8_t)(i * 7);
    for (int i = 0; i < 4; i++) for (int k = 0; k < ch[i].len; k++) { int o = (int)ch[i].at + k - 1000; ch[i].was[k] = file[o]; ch[i].now[k] = want[o] = (uint8_t)(file[o] ^ 0x5a); }
    g_ch = ch; g_nch = 4;
    int bad = 0;
    for (int a = 0; a <= N; a++)  /* the file in three reads, cut at every pair of places */
        for (int b = a; b <= N; b++) {
            memcpy(got, file, N);
            ov_apply(1000, got, (size_t)a); ov_apply(1000 + a, got + a, (size_t)(b - a)); ov_apply(1000 + b, got + b, (size_t)(N - b));
            bad += memcmp(got, want, N) != 0;
        }
    OK(!bad, "a read split anywhere gives the same bytes");
    memcpy(got, file, N);
    ov_apply(0, got, N); ov_apply(1200, got, N); ov_apply(5000, got, N);
    OK(!memcmp(got, file, N), "reads elsewhere stay as they are");
    memcpy(got, file, N); got[15] ^= 1;
    if (!setjmp(g_out)) ov_apply(1000, got, N);
    OK(g_said == 1, "a byte that is not the known one stops the game");
    {   /* the same for a thread: an answer instead of the message */
        const int said = g_said;
        uint8_t mine[N];
        memcpy(mine, file, N); mine[15] ^= 1;
        const int no = ov_apply_quiet(1000, mine, N);
        memcpy(mine, file, N);
        OK(no == -1 && ov_apply_quiet(1000, mine, N) == 0 && !memcmp(mine, want, N) && g_said == said, "on a thread: the same bytes, and only an answer when one is not the known one");
    }
    g_nch = 0;
    ov_apply(1000, got, N);
    OK(got[15] == (uint8_t)(file[15] ^ 1), "no list: nothing is touched or compared");
    g_ch = NULL;
    const char *why;
    fj_settings_t s;
    fj_defaults(&s); s.seed = 5;
    OK(!ov_start("x", NULL, 0, &why) && !ov_start("x", &s, 0, &why) && !ov_digest(), "no run, or nothing shuffled: no list, the archive is not even opened");
    s.chests = 1;
    OK(ov_start("x", &s, 0, &why) == -1 && why && !ov_digest(), "an archive that cannot be read: the run does not start");
    return g_fail;
}
