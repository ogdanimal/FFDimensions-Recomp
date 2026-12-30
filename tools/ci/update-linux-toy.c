/* A stand-in for the game, for update-linux-test.sh: the real update_linux.c, update_tar.c and version code around a program that does as TOY/mode says.
 * ffd update PACKAGE VERSION [ARGS ..]: updates itself as the core will. Any other start: it "plays". Every line it says goes to TOY/log */
#include "../../src/host/update_linux.h"
#include "../../src/host/update_ver.h"
#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
void rt_log(const char *f, ...);
#include <unistd.h>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../src/third_party/stb/stb_image.h"
#ifdef TOY_NEEDS
int needed(void);
#endif
int ffd113_main(void) { return 0; } void ffd113_set_import(void) {}  /* built as the library: what the new version's own check asks for (engine113.h) */
static void say(const char *f, va_list a) {
    char t[1024], p[600]; const char *d = getenv("TOY"); if (!d) return;
    int n = snprintf(t, sizeof t, "[%s] ", update_ver_own()); n += vsnprintf(t + n, sizeof t - (size_t)n - 1, f, a); if (t[n - 1] != '\n') t[n++] = '\n';
    snprintf(p, sizeof p, "%s/log", d); const int fd = open(p, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644); if (write(fd, t, (size_t)n) < 0) {} close(fd);
}
void update_need(int64_t n) { (void)n; }
void update_left(const char *names) { rt_log("left: %s", names); }
void rt_log(const char *f, ...) { va_list a; va_start(a, f); say(f, a); va_end(a); }
/* TOY_113: as in version 1.1.3, the library beside the program (a second build of this file, perhaps of another version) looks, unpacks and says that it lives; the
 * program itself does the start, the swap and the end */
static const char *(*e_own)(void) = update_ver_own; static update_why_t (*e_can)(int64_t) = update_sys_can; static void (*e_drop)(void) = update_sys_drop, (*e_lives)(void) = update_sys_lives;
static update_why_t (*e_unpack)(const uint8_t *, size_t, const char *, const atom_int *, atom_i64 *) = update_sys_unpack; static update_why_t (*e_try)(const atom_int *) = update_sys_try;
static void engine(void) {
    char p[600]; const ssize_t n = readlink("/proc/self/exe", p, sizeof p - 20); if (n <= 0 || !getenv("TOY_113")) return;
    p[n] = 0; strcpy(strrchr(p, '/') + 1, "libffd113.so"); void *h = dlopen(p, RTLD_NOW | RTLD_LOCAL); if (!h) { rt_log("no engine: %s", dlerror()); exit(9); }
    *(void **)&e_own = dlsym(h, "update_ver_own"); *(void **)&e_can = dlsym(h, "update_sys_can"); *(void **)&e_drop = dlsym(h, "update_sys_drop"); *(void **)&e_lives = dlsym(h, "update_sys_lives");
    *(void **)&e_unpack = dlsym(h, "update_sys_unpack"); *(void **)&e_try = dlsym(h, "update_sys_try"); rt_log("engine %s", e_own());
}
static void nap(int ms) { const struct timespec t = {ms / 1000, ms % 1000 * 1000000L}; nanosleep(&t, NULL); }
static void crash(int s) { const char *e = getenv("TOY_DUMP"); update_linux_word('X'); if (e) nap(atoi(e)); signal(s, SIG_DFL); raise(s); }  /* TOY_DUMP: so many ms until it is really gone, as where a program collects core dumps */
static volatile sig_atomic_t g_quit; static void quit(int s) { (void)s; g_quit = 1; }
int main(int argc, char **argv) {
    char mode[40] = "live", p[600], cwd[600] = ""; const char *d = getenv("TOY");
    char went[24]; int rc = update_sys_start(argc, argv);
    if (rc >= 0) return rc;
    snprintf(p, sizeof p, "%s/%s", d, argc > 1 && !strcmp(argv[1], "--update-check") ? "check" : "mode"); FILE *f = fopen(p, "r"); if (f) { if (fscanf(f, "%39s", mode) != 1) mode[0] = 0; fclose(f); }
    if (argc > 1 && !strcmp(argv[1], "--update-check")) { rt_log("check: %s", mode); if (!strcmp(mode, "bad")) return 4; if (!strcmp(mode, "hang")) nap(400000); if (!strcmp(mode, "crash")) abort(); if (!strcmp(mode, "zero")) return 0; return argc > 2 && !strcmp(argv[2], update_ver_own()) && update_sys_check() ? UPDATE_CHECK_GOOD : 5; }
#ifdef TOY_NEEDS
    needed();
#endif
    signal(SIGSEGV, crash); signal(SIGABRT, crash); signal(SIGTERM, quit);
    if ((rc = update_sys_boot(went)) >= 0) return rc;
    const int back = went[0] != 0;
    engine();
    if (getcwd(cwd, sizeof cwd) == NULL) strcpy(cwd, "?");
    int fds = 0; for (int i = 3; i < 64; i++) fds += fcntl(i, F_GETFD) >= 0;
    rt_log("start: back=%d pipe=%d fds=%d reopened=%s args=%s,%s cwd=%s", back, getenv("FFD_UPDATE_PIPE") != NULL, fds, getenv("FFD_REOPENED") ? "1" : "0", argc > 1 ? argv[1] : "", argc > 2 ? argv[argc - 1] : "", strrchr(cwd, '/') + 1);
    if (argc > 3 && !strcmp(argv[1], "update") && update_ver_newer(argv[3], e_own()) && !back) {
        static atom_int stop; static atom_i64 done; f = fopen(argv[2], "rb"); fseek(f, 0, SEEK_END); const size_t n = (size_t)ftell(f); rewind(f); uint8_t *b = malloc(n); if (fread(b, 1, n, f) != n) return 2; fclose(f);
        if (open("/dev/null", O_RDONLY) < 0) {}  /* a file left open, as a driver does it */
        setenv("FFD_REOPEN_WIN", "10 20 800 600 0", 1);
        int w = e_can((int64_t)n); rt_log("can: %d", w); if (w) return 10;
        w = e_unpack(b, n, argv[3], &stop, &done); rt_log("unpack: %d", w); if (w) return 11; if (getenv("TOY_PAUSE")) nap(1500);
        if (getenv("TOY_STOP")) { stop = 1; } w = e_try(&stop); rt_log("try: %d", w); if (w) { e_drop(); return 12; }
        rc = update_sys_swap(); rt_log("swap came back: %d", rc); return 13;
    }
    if (!strcmp(update_ver_own(), "0.9.6")) { nap(!strcmp(mode, "hold") ? 3000 : 50); rt_log("plays"); return 0; }  /* the old one just plays */
    if (!strcmp(mode, "slow")) { nap(4000); strcpy(mode, "live"); }
    if (!strcmp(mode, "live")) { e_lives(); rt_log("lives"); nap(100); return 0; }
    if (!strcmp(mode, "nonote") || !strcmp(mode, "nosync") || !strcmp(mode, "nonote1")) {  /* it lives, but the note can't be written: something lies in its way, or the disk says no (the test's own fsync) */
        snprintf(p, sizeof p, "%s/%s", d, strcmp(mode, "nosync") ? "game.update.txt.new" : "nosync"); mkdir(p, 0755); strcat(p, "/x"); mkdir(p, 0755); e_lives(); rt_log("lives");
        if (!strcmp(mode, "nonote1")) { rmdir(p); *strrchr(p, '/') = 0; rmdir(p); update_sys_closing(); }  /* only that one time; then the player closes the game */
        return 0;
    }
    if (!strcmp(mode, "exit3")) return 3;
    if (!strcmp(mode, "segv")) { *(volatile int *)0 = 1; }
    if (!strcmp(mode, "abort")) abort();
    if (!strcmp(mode, "linger")) {  /* a crash whose process is slow to go (a core dump, a slow machine): its lock on the folder is held for a while, although the guard has heard the end */
        if (!fork()) { const char *q = getenv("FFD_UPDATE_PIPE"); if (q) close(atoi(q)); q = getenv("TOY_DUMP"); nap(1500 + (q ? atoi(q) : 0)); _exit(0); }
        *(volatile int *)0 = 1;
    }
    if (!strcmp(mode, "close")) { update_sys_closing(); return 0; }
    if (!strcmp(mode, "child")) { if (!fork()) { execl("/bin/sleep", "sleep", "20", (char *)NULL); _exit(1); } nap(100); raise(SIGKILL); }  /* a browser that stays open */
    if (!strcmp(mode, "hang")) for (;;) nap(1000);  /* (SIGTERM is only noted, as SDL does it) */
    while (!g_quit) nap(50);  /* wait */
    update_sys_closing(); return 0;
}
