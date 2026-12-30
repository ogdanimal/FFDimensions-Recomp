/* reopen.h on Linux: the process replaces itself (exec) with a new start: same process id, same arguments, the environment it was started with. */
#if defined(__linux__) && !defined(__ANDROID__)
#include "reopen.h"
#include "../runtime/testhooks.h"
#include <SDL3/SDL.h>
#include "hidewin.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
extern char **environ;
static char **g_argv, **g_env, g_cwd[4096];
static int is_ours(const char *e) { return !strncmp(e, "FFD_REOPEN", 10) || !strncmp(e, "FFD_UPDATE_PIPE", 15) || !strncmp(e, "FFD_UPDATE_NOW", 14) || !strncmp(e, "FFD_UPDATE_BACK", 15); }  /* (FFD_REOPENED too; update_linux.c, update.c: only for one start) */
int reopen_begin(int argc, char **argv) {
    int n = 0;
    while (environ && environ[n]) n++;
    g_env = calloc((size_t)n + 3, sizeof *g_env);
    g_argv = calloc((size_t)argc + 1, sizeof *g_argv);
    if (!g_env || !g_argv) { g_env = NULL; return -1; }
    for (int i = 0, k = 0; i < n; i++) if (!is_ours(environ[i])) g_env[k++] = strdup(environ[i]);
    for (int i = 0; i < argc; i++) g_argv[i] = strdup(argv[i]);
    if (!getcwd(g_cwd, sizeof g_cwd)) g_cwd[0] = 0;
    return -1;
}
int reopen_possible(void) { return access("/proc/self/exe", X_OK) == 0; }
int reopen_now(int rc) {
    static char win[120], path[4096];
    char t[96];
    if (!reopen_env("FFD_REOPEN_ASK", t, sizeof t) || !g_env) return rc;
    const int ask = atoi(t);
    int n = 0;
    while (g_env[n]) n++;
    if (reopen_env("FFD_REOPEN_WIN", t, sizeof t)) { snprintf(win, sizeof win, "FFD_REOPEN_WIN=%s", t); g_env[n++] = win; }
    static char again[40];
    const int k = (reopen_env("FFD_REOPENED", t, sizeof t) ? atoi(t) : 0) + 1;
    snprintf(again, sizeof again, "FFD_REOPENED=%d", k);
    g_env[n] = again;
    char **av = g_argv, *a = reopen_test_args(k);
    if (a) {
        static char *ta[512];
        int i = 0;
        ta[i++] = g_argv[0];
        for (char *p = strtok(a, " "); p && i < 511; p = strtok(NULL, " ")) ta[i++] = p;
        av = ta;
    }
    fflush(NULL);
    if (g_cwd[0] && chdir(g_cwd)) {}
    DIR *d = opendir("/proc/self/fd");  /* nothing of this start stays open: files, the display, the graphics driver */
    if (d) {
        for (struct dirent *e; (e = readdir(d));) { int fd = atoi(e->d_name); if (fd > 2) fcntl(fd, F_SETFD, FD_CLOEXEC); }
        closedir(d);
    }
    if (!test_getenv("FFD_TEST_REOPEN_FAIL")) {  /* TEST: as if it could not be started */
        ssize_t L = readlink("/proc/self/exe", path, sizeof path - 1);
        if (L > 0) { path[L] = 0; execve(path, av, g_env); }
        execve("/proc/self/exe", av, g_env);  /* (the file was replaced meanwhile) */
    }
    fprintf(stderr, "reopen: %s\n", reopen_failed(ask));
    if (!reopen_env("FFD_NO_DIALOGS", t, sizeof t)) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Final Fantasy Dimensions", reopen_failed(ask), NULL);
    return rc ? rc : 1;
}
#endif
