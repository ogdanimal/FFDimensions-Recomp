/* old-updater DIR VERSION OWN [OUT]: the updater of a public version OWN looks at a release VERSION, with the release's files in DIR as "GitHub". For tools/old-updaters-check.sh, which builds
 * it from OWN's own source, as a release (no test switch: only the real keys count), once for each package name (PACKAGE). No socket.
 * DIR: list.json (GitHub's list), SHA256SUMS, SHA256SUMS.minisig, NOTES.txt, the package. OUT (Linux package only): it is really unpacked there, by OWN's own unpacker */
#include "update_job.h"
#include "sha256.h"
#if __has_include("atom.h")  /* the versions after 0.9.6.1: what two threads share is atomic */
typedef atom_int stop_t; typedef atom_i64 count_t;
#else
typedef volatile int stop_t; typedef volatile int64_t count_t;
#endif
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef UNPACK
#include "update_tar.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../third_party/stb/stb_image.h"
#endif
const char k_update_package[] = PACKAGE;
static char g_log[4000];
void rt_log(const char *f, ...) { va_list a; va_start(a, f); const size_t k = strlen(g_log); vsnprintf(g_log + k, sizeof g_log - k, f, a); va_end(a); }
typedef struct { char url[300]; uint8_t *b; size_t n; } file_t;
enum { LIST, SUMS, SIG, NOTES, PACK, FILES };
static file_t g[FILES];
static int bad, g_unpacked;
static const char *g_out;
static void is(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) { bad++; printf("     it said: %s\n", g_log); } }
static int fetch(const char *url, int64_t from, const char *ifr, const stop_t *stop, const net_sink_t *k) {
    (void)from; (void)ifr; (void)stop;
    const file_t *f = NULL;
    for (int i = 0; i < FILES; i++) if (!strcmp(g[i].url, url)) f = &g[i];
    net_head_t h = {.status = f ? 200 : 404, .length = f ? (int64_t)f->n : 0};
    if (!f) { printf("     asked for something else: %s\n", url); bad++; }
    if (k->head(k->u, &h)) return NET_STOPPED;
    for (size_t at = 0; f && at < f->n; at += 65536) if (k->data(k->u, f->b + at, f->n - at < 65536 ? f->n - at : 65536)) return NET_STOPPED;  /* in pieces, as the net brings it */
    return NET_OK;
}
/* the system's part: made up, but for the Linux unpacker */
update_why_t update_sys_can(int64_t n) { (void)n; return UPDATE_FINE; }
update_why_t update_sys_unpack(const uint8_t *b, size_t n, const char *v, const stop_t *stop, count_t *done) {
    (void)v; (void)stop; (void)done;
    g_unpacked = n == g[PACK].n && !memcmp(b, g[PACK].b, n);
#ifdef UNPACK
    if (g_out) {  /* as update_sys_unpack does it: the folder with the version in its name, else the plain one */
        char top[80]; snprintf(top, sizeof top, k_update_package, v); top[strlen(top) - 7] = 0;
        update_why_t r = update_tar_unpack(b, n, top, g_out, stop, done);
        if (r == UPDATE_WRONG_FILE) r = update_tar_unpack(b, n, "FFDimensions", g_out, stop, done);
        return r;
    }
#endif
    return UPDATE_FINE;
}
update_why_t update_sys_try(const stop_t *stop) { (void)stop; return UPDATE_FINE; }
void update_sys_drop(void) {}
static void read_all(const char *dir, const char *name, file_t *f) {
    char p[1000]; snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE *i = fopen(p, "rb");
    if (!i || fseek(i, 0, SEEK_END)) { printf("FAIL can't read %s\n", name); exit(1); }
    f->n = (size_t)ftell(i); rewind(i); f->b = malloc(f->n + 1);
    if (!f->b || fread(f->b, 1, f->n, i) != f->n) { printf("FAIL can't read %s\n", name); exit(1); }
    fclose(i);
}
static update_found_t F;
static int look(const char *own) { static stop_t stop; free(F.keep); g_log[0] = 0; update_job_look(fetch, own, &stop, &F); return F.state == UPDATE_FOUND; }
static update_why_t load(void) { static stop_t stop, phase; static count_t done; g_unpacked = 0; return update_job_load(fetch, &F, &stop, &phase, &done); }
int main(int argc, char **argv) {
    if (argc < 4) return 2;
    const char *dir = argv[1], *v = argv[2], *own = argv[3];
    char name[100];
    snprintf(name, sizeof name, k_update_package, v);
    read_all(dir, "list.json", &g[LIST]); read_all(dir, "SHA256SUMS", &g[SUMS]); read_all(dir, "SHA256SUMS.minisig", &g[SIG]); read_all(dir, "NOTES.txt", &g[NOTES]); read_all(dir, name, &g[PACK]);
#define DL "https://github.com/ogdanimal/FFDimensions-Recomp/releases/download/v"
    snprintf(g[LIST].url, sizeof g[LIST].url, "https://api.github.com/repos/ogdanimal/FFDimensions-Recomp/releases?per_page=20");
    snprintf(g[SUMS].url, sizeof g[SUMS].url, DL "%s/SHA256SUMS", v); snprintf(g[SIG].url, sizeof g[SIG].url, DL "%s/SHA256SUMS.minisig", v);
    snprintf(g[NOTES].url, sizeof g[NOTES].url, DL "%s/NOTES.txt", v); snprintf(g[PACK].url, sizeof g[PACK].url, DL "%s/%s", v, name);
    printf("-- %s, read by %s\n", name, own);
    is(look(own) && !strcmp(F.r.version, v), "finds this version as the newest");
    is(F.can == 1 && F.why == UPDATE_FINE && strlen(F.sha) == 64, "takes the signature, and the list names the package");
    is(F.r.size == (long long)g[PACK].n, "the package's size is the one in GitHub's list");
    is(strlen(F.notes) == g[NOTES].n && !memcmp(F.notes, g[NOTES].b, g[NOTES].n), "shows the notes, every letter of them");
    { update_found_t k; is(F.keep && update_job_kept(F.keep, F.keep_n, own, &k) && k.can == 1 && !strcmp(k.r.version, v), "still offers it at the next start without the net"); }
    g_out = argc > 4 ? argv[4] : NULL;
    is(load() == UPDATE_FINE && g_unpacked, g_out ? "takes the package and unpacks it" : "takes the package");
    g_out = NULL;
    /* one changed byte. In the signature: inside its own line, behind the comment */
    static const char *const what[FILES] = {NULL, "a changed byte in SHA256SUMS: not offered", "a changed byte in the signature: not offered", "a changed byte in the notes: none are shown", "a changed byte in the package: refused before it is unpacked"};
    for (int i = SUMS; i < FILES; i++) {
        const uint8_t *nl = memchr(g[i].b, '\n', g[i].n);
        uint8_t *at = g[i].b + (i == SIG && nl ? (size_t)(nl - g[i].b) + 30 : i == SUMS ? 5 : g[i].n / 2), was = *at;
        *at = was == '1' ? '2' : was == 'A' ? 'B' : i == SUMS ? '1' : i == SIG ? 'A' : (uint8_t)(was ^ 1);
        const int found = look(own);
        if (i == SUMS || i == SIG) is(found && !F.can && !F.notes[0] && load() != UPDATE_FINE && !g_unpacked, what[i]);
        else if (i == NOTES) is(found && !F.notes[0], what[i]);
        else is(found && F.can && load() == UPDATE_WRONG_FILE && !g_unpacked, what[i]);
        *at = was;
    }
    is(look(own) && F.can == 1 && load() == UPDATE_FINE, "and all as it was: taken again");
    return bad != 0;
}
