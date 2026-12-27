/* Unit test of src/runtime/obbfile.c (tools/ci/host-checks.sh runs it on Linux; on Windows, where an open file blocks its removal, by hand). Makes its own files
 *   cc -O1 -Wall -Werror -o obbfile-test tools/win/obbfile-test.c && ./obbfile-test [FOLDER [MAIN.OBB]]      with MAIN.OBB: every byte of it, read both ways */
#define FFD_TESTHOOKS_H
#include <stdlib.h>
static const char *test_getenv(const char *n) { (void)n; return NULL; }
#include "../../src/runtime/obbfile.c"
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#define RMDIR(p) _rmdir(p)
#else
#include <pthread.h>
#include <unistd.h>
#define MKDIR(p) mkdir(p, 0755)
#define RMDIR(p) rmdir(p)
#endif
static int g_fail;
#define OK(c, name) do { if (c) printf("PASS %s\n", name); else { printf("FAIL %s\n", name); g_fail = 1; } } while (0)
static char g_dir[600], g_p[700], g_q[700];
static int kept(void) { int n = 0; for (int i = 0; i < KEPT; i++) n += g_kept[i].f != NULL; return n; }
static void later(void) { for (int i = 0; i < KEPT; i++) g_kept[i].id.seen = 0; }  /* as if a second had gone by */
static int out(void) { int n = 0; for (int i = 0; i < LENT; i++) n += g_lent[i].f != NULL; return n; }
static void make(const char *p, int seed, int n) { FILE *f = fopen(p, "wb"); if (!f) exit(2); for (int i = 0; i < n; i++) fputc((i * 31 + (i >> 8) + seed) & 255, f); fclose(f); }
static int right(FILE *f, int at, int seed) { int bad = fseek(f, at, SEEK_SET) != 0; for (int i = at; i < at + 300; i++) bad |= fgetc(f) != ((i * 31 + (i >> 8) + seed) & 255); return !bad; }
#ifndef _WIN32
static void *reader(void *a) { for (int k = 0; k < 3000; k++) { FILE *f = obbfile_open(g_p); if (!f || !right(f, (int)((k * 7919u + (size_t)a) % 50000), 5)) return (void *)1; obbfile_close(f); if (k % 50 == 0) obbfile_let_go(); } return NULL; }
#endif
int main(int c, char **v) {
    char here[600];  /* (beside the program, not where it is started) */
    snprintf(here, sizeof here, "%s", v[0]);
    char *e = strrchr(here, '/');
#ifdef _WIN32
    if (strrchr(here, '\\') > e) e = strrchr(here, '\\');
#endif
    if (e) *e = 0; else snprintf(here, sizeof here, ".");
    snprintf(g_dir, sizeof g_dir, "%.500s/obbfile-test-files", c > 1 ? v[1] : here);
    MKDIR(g_dir);
    snprintf(g_p, sizeof g_p, "%s/a.obb", g_dir); snprintf(g_q, sizeof g_q, "%s/b.tmp", g_dir);
    make(g_p, 5, 60000);
    FILE *f = obbfile_open(g_p);
    OK(f && ftell(f) == 0 && right(f, 41000, 5), "reads the file");
    OK(obbfile_close(f) == 0 && kept() == 1, "closed: laid aside");
    FILE *g = obbfile_open(g_p);
    OK(g == f && ftell(g) == 0 && !kept() && right(g, 100, 5), "the same one again, from its start");
    fseek(g, 0, SEEK_END); (void)fgetc(g);
    FILE *h = obbfile_open(g_p);
    OK(h && h != g && ftell(h) == 0 && right(h, 7, 5) && fgetc(g) == EOF, "two at once: one each, each with its own place");
    obbfile_close(g);
    g = obbfile_open(g_p);
    OK(!feof(g) && right(g, 9, 5), "no end of file is left over from the one before");
    obbfile_close(g); obbfile_close(h);
    OK(kept() == 2 && !out(), "both laid aside");
    later(); f = obbfile_open(g_p); h = obbfile_open(g_p); OK(f && h && f != h && !kept() && right(f, 3, 5) && right(h, 4, 5), "looked at again: still the same ones"); obbfile_close(f); obbfile_close(h);
    obbfile_let_go();
    OK(!kept(), "let go: nothing stays open");
    make(g_q, 9, 60001);
    OK(remove(g_p) == 0 && rename(g_q, g_p) == 0, "it can be replaced");
    f = obbfile_open(g_p);
    OK(right(f, 500, 9), "the new file is read");
    obbfile_close(f);
    make(g_q, 77, 60002);
#ifndef _WIN32
    OK(rename(g_q, g_p) == 0, "replaced while it is laid aside");
    later();
#else
    obbfile_let_go(); remove(g_p); OK(rename(g_q, g_p) == 0, "replaced again");
#endif
    f = obbfile_open(g_p);
    OK(right(f, 500, 77), "never the old one");
    obbfile_let_go();
    obbfile_close(f);
    OK(!kept(), "one that was in use when all was let go is closed, not laid aside");
    OK(obbfile_open("no/such/file.obb") == NULL && !out(), "no such file");
    FILE *m[LENT + 3];
    int all = 1;
    for (int i = 0; i < LENT + 3; i++) { m[i] = obbfile_open(g_p); all &= m[i] && right(m[i], i * 100, 77); }
    for (int i = 0; i < LENT + 3; i++) all &= obbfile_close(m[i]) == 0;
    OK(all && kept() == KEPT && !out(), "many at once");
#ifndef _WIN32
    obbfile_let_go(); make(g_p, 5, 60000);
    pthread_t t[4]; void *r; int bad = 0;
    for (size_t i = 0; i < 4; i++) pthread_create(&t[i], NULL, reader, (void *)(i * 977));
    for (int i = 0; i < 4; i++) { pthread_join(t[i], &r); bad |= r != NULL; }
    OK(!bad && !out(), "four threads");
#endif
    if (c > 2) {
        static unsigned char a[1 << 16], b[1 << 16];
        FILE *o = fopen(v[2], "rb"); int same = o != NULL; long long n = 0;
        for (long at = 0; same; at += (long)sizeof a) {
            const size_t x = fread(a, 1, sizeof a, o);
            FILE *k = obbfile_open(v[2]);
            same = k && !fseek(k, at, SEEK_SET) && fread(b, 1, sizeof b, k) == x && !memcmp(a, b, x);
            if (k) obbfile_close(k);
            n += (long long)x;
            if (x < sizeof a) break;
        }
        if (o) fclose(o);
        printf("%lld bytes compared\n", n); OK(same && n > 1000000, "the whole main.obb");
        obbfile_let_go();
    }
    f = obbfile_open(g_p);
    obbfile_no_more();
    obbfile_close(f);
    f = obbfile_open(g_p); const int rd = f != NULL; obbfile_close(f);
    OK(rd && !kept() && !out(), "no more: still read, never kept");
    OK(remove(g_p) == 0 && RMDIR(g_dir) == 0, "file and folder can be removed");
    return g_fail;
}
