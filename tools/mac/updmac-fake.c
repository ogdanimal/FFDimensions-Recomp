/* A stand-in for the game, for tools/mac/updmac-test.py: the real update_mac.c, and a "game" that does what Contents/Resources/behave.txt says.
 * Built with FFD_APP_VERSION "0.9.5" to "0.9.8". FAKE_ZIP: update from that file, FAKE_FROM (0.9.6) to FAKE_TO (0.9.7), only when it isn't just back. FAKE_LOG: what
 * happened. In place of reopen_mac.c only its last step: this process becomes the program that lies there now. Nothing here opens a window. */
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
static int no_note(const char *p) {  /* FAKE_NO_NOTE=0.9.7[:2]: that version can't write the update's note (as on a full disk), or not the first two times; everything else goes on */
    static int k;
    const char *e = getenv("FAKE_NO_NOTE"); const size_t n = strlen(p), v = strlen(FFD_APP_VERSION);
    if (!e || strncmp(e, FFD_APP_VERSION, v) || (e[v] && e[v] != ':') || n < 10 || strcmp(p + n - 9, "/note.tmp") || (e[v] && ++k > atoi(e + v + 1))) return 0;
    errno = ENOSPC;
    return 1;
}
#define open(p, ...) (no_note(p) ? -1 : open(p, __VA_ARGS__))
#include "../../src/host/update_mac.c"
#undef open
#include "../../src/host/update_name.c"
#include "../../src/host/update_ver.c"
#include <sys/statvfs.h>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "../../src/third_party/stb/stb_image.h"

int hidewin_on(void) { return 1; }
int hidewin_kept(const char *w) { (void)w; return 1; }
long long datadir_free_bytes(const char *p) { struct statvfs s; const char *e = getenv("FAKE_ROOM"); return e ? atoll(e) : statvfs(p, &s) ? -1 : (long long)s.f_bavail * (long long)s.f_frsize; }
int reopen_env(const char *k, char *o, size_t n) { const char *e = getenv(k); snprintf(o, n, "%s", e ? e : ""); return o[0] != 0; }
int reopen_now(int rc) {
    char w[60], exe[P + 200];
    const int fd = update_mac_hand(w, sizeof w);
    char **env = env_with(environ, fd >= 0 ? w : NULL);
    if (fd >= 0) fcntl(fd, F_SETFD, 0);
    snprintf(exe, sizeof exe, "%s", prog(g_app));
    execve(exe, g_argv, env);
    return rc;
}

void update_need(int64_t n) { char t[30]; snprintf(t, sizeof t, "%lld", (long long)n); setenv("FAKE_NEED", t, 1); }
void update_left(const char *names) { setenv("FAKE_LEFT", names, 1); }
static void tell(const char *f, ...) {
    va_list a;
    char t[300];
    const char *p = getenv("FAKE_LOG");
    va_start(a, f); vsnprintf(t, sizeof t, f, a); va_end(a);
    FILE *o = p ? fopen(p, "ab") : NULL;
    if (o) { fprintf(o, "%s %s\n", update_ver_own(), t); fclose(o); }
}
static uint8_t *whole(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); rewind(f);
    uint8_t *d = malloc(*n + 1);
    if (fread(d, 1, *n, f) != *n) *n = 0;
    d[*n] = 0;
    fclose(f);
    return d;
}
static void behave(char how[40]) {
    char p[P + 60];
    size_t n;
    if (!init()) return;
    snprintf(p, sizeof p, "%s/Contents/Resources/behave.txt", g_hidden ? g_other : g_app);
    char *b = (char *)whole(p, &n);
    if (b) sscanf(b, "%39s", how);
    free(b);
}
static void *canceller(void *s) { usleep(1000); *(atom_int *)s = 1; return NULL; }
int main(int argc, char **argv) {
    char how[40] = "lives";
    char went[24] = "";
    const int launched = getenv("RECOMPLAUNCHER") != NULL;  /* as in update.c: such a start leaves the update alone */
    int r = update_sys_start(argc, argv);
    if (r < 0 && !launched) r = update_sys_boot(went);
    if (r != -1) return r;
    behave(how);
    if (argc > 1 && !strcmp(argv[1], "--update-check")) {
        if (!strcmp(how, "badcheck")) return 5;
        if (!strcmp(how, "hangcheck")) sleep(60);
        return argc > 2 && !strcmp(argv[2], update_ver_own()) && update_sys_check() ? UPDATE_CHECK_GOOD : 1;
    }
    tell(!went[0] ? "runs" : strcmp(went, update_ver_own()) ? "runs, went back" : "runs, no way back");
    if (getenv("FAKE_HOW")) snprintf(how, sizeof how, "%s", getenv("FAKE_HOW"));
    if (getenv("FAKE_LATE")) usleep((useconds_t)atoi(getenv("FAKE_LATE")) * 1000);  /* it has been running for a while */
    const char *zip = getenv("FAKE_ZIP");
    const char *from = getenv("FAKE_FROM"), *to = getenv("FAKE_TO");
    if (zip && !launched && !went[0] && !strcmp(update_ver_own(), from ? from : "0.9.6")) {
        size_t n = 0;
        atom_int stop = 0;
        atom_i64 done = 0;
        pthread_t t;
        uint8_t *d = whole(zip, &n);
        update_why_t w = getenv("FAKE_NOCAN") ? UPDATE_FINE : update_sys_can((int64_t)n);
        if (w != UPDATE_FINE) { if (w == UPDATE_NO_ROOM) tell("needs %s", getenv("FAKE_NEED")); if (w == UPDATE_LEFTOVERS) tell("left %s", getenv("FAKE_LEFT")); tell("can %d", (int)w); return 40; }
        if (getenv("FAKE_CANCEL")) pthread_create(&t, NULL, canceller, (void *)&stop);
        w = update_sys_unpack(d, n, to ? to : "0.9.7", &stop, &done);
        if (w != UPDATE_FINE) { tell("unpack %d", (int)w); return 41; }
        if (done != (int64_t)n) { tell("progress ends at %lld of %lld", (long long)done, (long long)n); return 44; }
        w = getenv("FAKE_NOTRY") ? UPDATE_FINE : update_sys_try(&stop);
        if (w != UPDATE_FINE) { tell("try %d", (int)w); update_sys_drop(); return 42; }
        const int r2 = update_sys_swap();
        if (r2 < 0) { tell("stays %d", r2 < -1 ? -100 - r2 : 0); unsetenv("FAKE_ZIP"); return reopen_now(0); }  /* as the core does */
        return r2;
    }
    if (getenv("FAKE_MOST")) {  /* so a start that swaps for ever ends */
        size_t n = 0; char *t = (char *)whole(getenv("FAKE_LOG"), &n); int k = 0;
        for (char *q = t; q && (q = strstr(q, " runs")); q++) k++;
        if (k > atoi(getenv("FAKE_MOST"))) { tell("TOO OFTEN"); return 9; }
    }
    if (!strcmp(how, "crash")) kill(getpid(), SIGKILL);  /* (abort() would write a crash report on the tester's Mac) */
    if (!strcmp(how, "exit3")) return 3;
    if (!strcmp(how, "closing")) { update_sys_closing(); return 0; }
    if (!strcmp(how, "hang")) for (;;) sleep(60);  /* no word, and it doesn't end by itself */
    if (!strcmp(how, "wait")) { sleep(3); return 0; }  /* no word yet */
    if (!launched) update_sys_lives();
    for (int i = 0; !launched && i < 300 && there(g_side); i++) usleep(10000);  /* the thread that clears up */
    if (getenv("FAKE_STAY")) usleep((useconds_t)atoi(getenv("FAKE_STAY")) * 1000);
    tell("lived");
    return 0;
}
