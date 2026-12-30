/* see update_linux.h; test: tools/ci/update-linux-test.sh (a stand-in program, every kind of end, stopped after every step) */
#if defined(__linux__) && !defined(__ANDROID__)
#define _GNU_SOURCE
#include "update_linux.h"
#include "engine113.h"
#include "update_tar.h"
#include "update_ver.h"
#include "../runtime/testhooks.h"
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

void rt_log(const char *fmt, ...);
extern char **environ;
const char k_update_package[] = "FFDimensions-linux-x64-v%s.tar.gz";
enum { P = 4096, EXCHANGE = 2, NOT_OVER = 1 };  /* renameat2's two ways (its names need a newer header) */
static char g_game[P], g_side[P + 16], g_note[P + 16], g_cwd[P];   /* "" = not known: nothing is ever done */
static int g_lock = -1;
static char **g_argv, **g_env;

static void cut(int step) {  /* TEST: the power goes here */
    const char *e = test_getenv("FFD_UPDATE_TEST_CUT");
    if (e && atoi(e) == step) _exit(99);
}
static int places(void) {
    if (g_game[0]) return 1;
    char p[P];
    const ssize_t n = readlink("/proc/self/exe", p, sizeof p - 1);
    if (n <= 0 || n > P - 100) return 0;
    p[n] = 0;
    char *s = strrchr(p, '/');
    if (!s || s == p) return 0;
    *s = 0;
    if (!strrchr(p, '/') || strrchr(p, '/') == p) return 0;  /* (a program in /bin or the like is no package of ours) */
    snprintf(g_side, sizeof g_side, "%s.update", p); snprintf(g_note, sizeof g_note, "%s.update.txt", p); snprintf(g_game, sizeof g_game, "%s", p);
    return 1;
}
static int sync_parent(void) {
    char p[P];
    snprintf(p, sizeof p, "%s", g_game);
    *strrchr(p, '/') = 0;
    const int fd = open(p, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return 0;
    const int ok = !fsync(fd);
    close(fd);
    return ok;
}

/* ---- the note ---- */
enum { SWAPS = 3 };  /* a note allows one swap forward, one back, and one more for a stop between the count and the swap. After that none, whatever everything else says: no loop */
enum { NONE, UNPACK, SWAP, BACK, DONE };  /* UNPACK: GAME.update is being filled or full, and was never GAME; SWAP: about to be swapped, or it is; BACK: about to go back, or it
                                            * did; DONE: the new version lives, the old one is being taken away */
typedef struct { int step, starts, closed, swaps; char from[UPDATE_VER], to[UPDATE_VER], word[33]; } note_t;
static uid_t me(void) { const char *e = test_getenv("FFD_UPDATE_TEST_UID"); return e ? (uid_t)atoi(e) : geteuid(); }  /* TEST: what lies there belongs to somebody else */
static int whole_file(const char *path, const char *text, mode_t mode) {  /* whole or not at all, never through a link that lies there */
    char t[P + 64];
    snprintf(t, sizeof t, "%s.new", path);
    unlink(t);
    const int fd = open(t, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode);
    if (fd < 0) return 0;
    const ssize_t k = (ssize_t)strlen(text);
    const int ok = write(fd, text, (size_t)k) == k && !fsync(fd);
    if (close(fd) || !ok || rename(t, path)) { unlink(t); return 0; }
    return 1;
}
static ssize_t own_file(const char *path, char *o, size_t n) {  /* a plain file of this user, no link; -1 = none, or not such a one */
    struct stat s;
    const int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return -1;
    const ssize_t k = !fstat(fd, &s) && S_ISREG(s.st_mode) && s.st_uid == me() ? read(fd, o, n - 1) : -1;
    close(fd);
    o[k > 0 ? k : 0] = 0;
    return k;
}
static int note_write(const note_t *n) {
    char s[260];
    snprintf(s, sizeof s, "step=%d\nstarts=%d\nclosed=%d\nswaps=%d\nfrom=%s\nto=%s\nword=%s\nend\n", n->step, n->starts, n->closed, n->swaps, n->from, n->to, n->word);
    return whole_file(g_note, s, 0600) && sync_parent();
}
static int note_read(note_t *n) {  /* 1 = read, 0 = there is none, -1 = it can't be read, or it is not this user's */
    char s[260] = "";
    struct stat st;
    memset(n, 0, sizeof *n);
    if (lstat(g_note, &st)) return 0;
    int end = 0;
    if (own_file(g_note, s, sizeof s) <= 0 || sscanf(s, "step=%d starts=%d closed=%d swaps=%d from=%23s to=%23s word=%32[0-9a-f] en%n", &n->step, &n->starts, &n->closed, &n->swaps, n->from, n->to, n->word, &end) != 7 || n->swaps < 0
        || strcmp(s + end, "d\n") || strlen(n->word) != 32 || n->step < UNPACK || n->step > DONE || !update_ver_ok(n->from) || !update_ver_ok(n->to)) { memset(n, 0, sizeof *n); return -1; }
    return 1;
}

/* ---- are the note and the folder beside the game really ours? They lie where others may write: another user of this computer, or an archive that the player unpacks
 * there. So an update makes up a random word and writes it into the note and into a file INSIDE each of the two folders, with what the folder is: "old" (it was GAME
 * when the update began) or "new" (the unpacked one). Only who can write into the game's own folder can do that. Without it nothing is moved, deleted or started.
 * And "old" or "new" stands for where the swap is, not the version numbers: a launcher may put any version over ours at any time */
enum { OLD = 1, NEW = 2 };
static const char k_word[] = ".ffd-update";
static int word_write(const char *dir, const char *word, int what) {
    char p[P + 64], t[48];
    snprintf(p, sizeof p, "%s/%s", dir, k_word); snprintf(t, sizeof t, "%s %s\n", word, what == OLD ? "old" : "new");
    return whole_file(p, t, 0600);
}
static int word_read(const char *dir, char word[33]) {  /* OLD, NEW, 0 = no word of ours in there */
    char p[P + 64], t[48], k[4] = "";
    struct stat s;
    int end = 0;
    word[0] = 0;
    snprintf(p, sizeof p, "%s/%s", dir, k_word);
    if (lstat(dir, &s) || !S_ISDIR(s.st_mode) || (dir == g_side && s.st_uid != me()) || own_file(p, t, sizeof t) <= 0) return 0;
    if (sscanf(t, "%32[0-9a-f] %3[a-z]%n", word, k, &end) != 2 || strlen(word) != 32 || strcmp(t + end, "\n")) return 0;
    return !strcmp(k, "old") ? OLD : !strcmp(k, "new") ? NEW : 0;
}
static int bound(const note_t *n) {  /* what GAME is, when the note (NULL = there is none that can be read) and GAME.update belong to it; 0 = they don't */
    char a[33], b[33];
    struct stat s;
    const int g = word_read(g_game, a);
    if (!g || (n && strcmp(a, n->word))) return 0;
    if (lstat(g_side, &s)) return n && errno == ENOENT ? g : 0;
    const int w = word_read(g_side, b);
    if (w) return w != g && !strcmp(a, b) ? g : 0;
    return n && n->step == UNPACK && g == OLD && S_ISDIR(s.st_mode) && s.st_uid == me() ? g : 0;  /* (cut off while it was being filled) */
}
static void note_gone(void) {
    char p[P + 64];
    unlink(g_note); sync_parent();
    snprintf(p, sizeof p, "%s/%s", g_game, k_word); unlink(p);
}

/* ---- the two folders ---- */
static int swap(note_t *n, int to) {  /* in one step; never with two renames: between them there would be no game. to: what GAME is afterwards */
    if (n->swaps >= SWAPS) { rt_log("update: no more swaps for this update\n"); return 0; }
    n->swaps++;
    if (!note_write(n)) { rt_log("update: the note could not be written: no swap\n"); return 0; }
    cut(to == NEW ? 2 : 5);
    if (bound(n) != OLD + NEW - to || syscall(SYS_renameat2, AT_FDCWD, g_side, AT_FDCWD, g_game, EXCHANGE)) { rt_log("update: the folders were not swapped (%s)\n", strerror(errno)); return 0; }
    if (bound(n) != to) {  /* somebody has changed the folder in between: as it was, and nothing is started from it */
        rt_log("update: the folder beside the game is not the one that was made\n");
        syscall(SYS_renameat2, AT_FDCWD, g_side, AT_FDCWD, g_game, EXCHANGE);
        return 0;
    }
    return sync_parent(), 1;
}
static int gone_entry(const char *p, const struct stat *s, int kind, struct FTW *f) { (void)s; (void)f; return kind == FTW_DP ? rmdir(p) : unlink(p); }
/* the unpacked new version away again: only before the swap, when the note says that this program filled the folder: nobody else's files are in it then */
static void drop_new(void) { if (nftw(g_side, gone_entry, 16, FTW_DEPTH | FTW_PHYS | FTW_MOUNT) && errno != ENOENT) rt_log("update: the unpacked version could not be taken away (%s)\n", strerror(errno)); }
static char *list_read(const char *dir) {  /* a package's files.txt: its own files, one a line, files.txt too. NULL = none, or it is odd */
    char p[P + 16], *t = NULL;
    snprintf(p, sizeof p, "%s/files.txt", dir);
    FILE *f = fopen(p, "rbe");
    if (!f) return NULL;
    if ((t = calloc(1, 65536))) {
        const size_t n = fread(t, 1, 65535, f);
        int self = 0;
        if (!n || n == 65535 || t[n - 1] != '\n') { free(t); t = NULL; }
        for (char *l = t, *e; l && *l; l = e + 1) { e = strchr(l, '\n'); *e = 0; const int ok = update_name_ok(l); self |= !strcmp(l, "files.txt"); *e = '\n'; if (!ok) { free(t); t = NULL; break; } }
        if (t && !self) { free(t); t = NULL; }
    }
    fclose(f);
    return t;
}
static int listed(const char *list, const char *name) {  /* 1 = a file of the package, 2 = a folder with files of it, 0 = not its own */
    const size_t n = strlen(name);
    for (const char *l = list; *l; l = strchr(l, '\n') + 1) if (!strncmp(l, name, n)) { if (l[n] == '\n') return 1; if (l[n] == '/') return 2; }
    return 0;
}
static int same_file(const char *a, const char *b) {  /* two plain files with the same bytes */
    struct stat s, t;
    if (lstat(a, &s) || lstat(b, &t) || !S_ISREG(s.st_mode) || !S_ISREG(t.st_mode) || s.st_size != t.st_size) return 0;
    FILE *f = fopen(a, "rbe"), *g = fopen(b, "rbe");
    char x[8192], y[8192];
    int same = f && g;
    for (size_t n = 1; same && n;) { n = fread(x, 1, sizeof x, f); same = fread(y, 1, sizeof y, g) == n && !memcmp(x, y, n); }
    same = same && !ferror(f) && !ferror(g);
    if (f) fclose(f);
    if (g) fclose(g);
    return same;
}
/* what is not the package's own goes from the side folder into GAME, each by one rename, never over something: run as often as you like */
static void carry(const char *list, const char *sub, int deep) {
    char d[P + 400], a[2 * P], b[2 * P], name[600];
    snprintf(d, sizeof d, "%s%s%s", g_side, *sub ? "/" : "", sub);
    DIR *o = opendir(d);
    if (!o) return;
    for (struct dirent *e; (e = readdir(o));) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || (!*sub && !strcmp(e->d_name, k_word))) continue;
        if ((size_t)snprintf(name, sizeof name, "%s%s%s", sub, *sub ? "/" : "", e->d_name) >= sizeof name) continue;
        snprintf(a, sizeof a, "%s/%s", g_side, name); snprintf(b, sizeof b, "%s/%s", g_game, name);
        const int own = listed(list, name);
        struct stat s;
        if (own == 1 || lstat(a, &s)) continue;
        if (own == 2 && S_ISDIR(s.st_mode)) { const int made = !mkdir(b, 0755); if (deep < 16) carry(list, name, deep + 1); if (made) rmdir(b); continue; }  /* (a folder only the other version has: stays only when something came into it) */
        struct stat t;
        if (!syscall(SYS_renameat2, AT_FDCWD, a, AT_FDCWD, b, NOT_OVER)) { rt_log("update: a file of the player's moved along: %s\n", name); cut(8); }
        else if (errno == EEXIST && same_file(a, b)) unlink(a);
        else if (S_ISDIR(s.st_mode) && !lstat(b, &t) && S_ISDIR(t.st_mode) && deep < 16) { carry(list, name, deep + 1); rmdir(a); }  /* (on both sides, as after a launcher wrote into the new one: what is missing comes) */
        else rt_log("update: your file stays in %s\n", a);
    }
    closedir(o);
}
static void carry_all(void) {
    char *l = list_read(g_side);
    if (!l) { rt_log("update: no list in %s: nothing of it is moved or taken away\n", g_side); return; }
    carry(l, "", 0);
    free(l);
}
static int drop_old(void) {  /* the old version away, by its own list: what else is in there stays. 0 = not now: a game runs from it (started in the moment of the swap) */
    char p[2 * P];
    const int fd = open(g_side, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), busy = fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) && errno == EWOULDBLOCK;
    if (fd >= 0) close(fd);
    if (fd < 0) return 1;
    if (busy) { rt_log("update: a game still runs from %s: it goes later\n", g_side); return 0; }
    char *l = list_read(g_side);
    for (int pass = 0; l && pass < 2; pass++) for (char *a = l, *e; *a; a = e + 1) {
        e = strchr(a, '\n'); *e = 0;
        snprintf(p, sizeof p, "%s/%s", g_side, a);
        if (!pass) { if (strcmp(a, "files.txt")) { unlink(p); cut(9); } }  /* the list last: a stop in the middle can go on */
        else for (char *s; (s = strrchr(p, '/')) && strlen(p) > strlen(g_side) + 1;) { *s = 0; if (strlen(p) <= strlen(g_side) || rmdir(p)) break; }
        *e = '\n';
    }
    if (l) { snprintf(p, sizeof p, "%s/files.txt", g_side); unlink(p); }
    free(l);
    int more = 0;
    DIR *d = opendir(g_side);
    for (struct dirent *e; d && (e = readdir(d));) more += strcmp(e->d_name, ".") && strcmp(e->d_name, "..") && strcmp(e->d_name, k_word);
    if (d) closedir(d);
    snprintf(p, sizeof p, "%s/%s", g_side, k_word);
    if (!more) { unlink(p); rmdir(g_side); return 1; }
    for (int i = 1; i < 100; i++) {  /* files of the player's that found their place taken: kept under a name of their own, so that the next update has room */
        snprintf(p, sizeof p, "%s.your-files-%d", g_game, i);
        if (syscall(SYS_renameat2, AT_FDCWD, g_side, AT_FDCWD, p, NOT_OVER)) { if (errno == EEXIST) continue; break; }
        rt_log("update: files that are not ours were kept in %s\n", p);
        strcat(p, "/"); strcat(p, k_word); unlink(p);
        break;
    }
    return 1;
}
static void clear_side(note_t *n) {  /* GAME stays as it is: what is the player's comes over, the rest and the note go */
    carry_all();
    if (drop_old()) note_gone();
    else if (n->step) { n->step = DONE; note_write(n); }
}

/* only when this has worked may anything of the old version be deleted: a note that still says SWAP takes what is left of it for a way back. Else all stays, and the next start tries again */
static int done_write(note_t *n) {
    n->step = DONE;
    const int ok = note_write(n);
    if (!ok) rt_log("update: the note could not be written: the old version stays for now\n");
    return ok;
}

/* ---- the way back, and the guard ---- */
static int go_back(const note_t *from) {  /* 1 = GAME is the old version again */
    note_t n = *from;
    n.step = BACK;
    if (!swap(&n, OLD)) return 0;
    cut(6);
    carry_all();
    return 1;
}
static void only_ours(void) {  /* nothing of this start stays open in the next: files, the display, the graphics driver */
    DIR *d = opendir("/proc/self/fd");
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) { const int fd = atoi(e->d_name); if (fd > 2) fcntl(fd, F_SETFD, FD_CLOEXEC); }
    closedir(d);
}
static int is_ours(const char *e) { return !strncmp(e, "FFD_REOPEN", 10) || !strncmp(e, "FFD_UPDATE_PIPE", 15) || !strncmp(e, "FFD_UPDATE_NOW", 14) || !strncmp(e, "FFD_UPDATE_BACK", 15); }
static void args(int argc, char **argv) {
    int n = 0, k = 0;
    while (environ && environ[n]) n++;
    g_argv = calloc((size_t)argc + 1, sizeof *g_argv); g_env = calloc((size_t)n + 4, sizeof *g_env);
    for (int i = 0; g_argv && i < argc; i++) g_argv[i] = strdup(argv[i]);
    for (int i = 0; g_env && i < n; i++) if (!is_ours(environ[i])) g_env[k++] = strdup(environ[i]);
    if (!getcwd(g_cwd, sizeof g_cwd)) g_cwd[0] = 0;
}
static void start(int pipe) {  /* becomes the program in GAME, with the arguments, the environment and the folder this start had; comes back only when it can't be started */
    static char v[2][160];
    char p[P + 8];
    const char *win = getenv("FFD_REOPEN_WIN");
    int n = 0;
    if (!g_argv || !g_env) return;
    while (g_env[n]) n++;
    const int all = n;
    if (win) { snprintf(v[0], sizeof v[0], "FFD_REOPEN_WIN=%s", win); g_env[n++] = v[0]; g_env[n++] = "FFD_REOPENED=1"; }  /* the window comes up where it was (reopen.h) */
    only_ours();
    if (pipe >= 0) { fcntl(pipe, F_SETFD, 0); snprintf(v[1], sizeof v[1], "FFD_UPDATE_PIPE=%d", pipe); g_env[n++] = v[1]; }
    g_env[n] = NULL;
    if (g_cwd[0] && chdir(g_cwd)) {}  /* (by name: after a swap the open one is in the other folder) */
    snprintf(p, sizeof p, "%s/ffd", g_game);
    fflush(NULL);
    execve(p, g_argv, g_env);
    rt_log("update: %s could not be started (%s)\n", p, strerror(errno));
    g_env[all] = NULL;
}
static volatile sig_atomic_t g_term;
static void on_term(int s) { (void)s; g_term = 1; }
static int guard(int argc, char **argv) {  /* ffd --update-guard GAME READ READY [the start's own arguments ..] */
    if (argc < 5 || strcmp(argv[1], "--update-guard")) return -1;
    const int rd = atoi(argv[3]), ready = atoi(argv[4]);
    note_t n;
    struct sigaction sa = {.sa_handler = on_term};  /* (no SA_RESTART: a read ends) */
    sigaction(SIGTERM, &sa, NULL); sigaction(SIGINT, &sa, NULL); sigaction(SIGHUP, &sa, NULL); signal(SIGPIPE, SIG_IGN);
    setsid();
    snprintf(g_game, sizeof g_game, "%.*s", P - 100, argv[2]); snprintf(g_side, sizeof g_side, "%s.update", g_game); snprintf(g_note, sizeof g_note, "%s.update.txt", g_game);
    argv[4] = argv[0];
    args(argc - 4, argv + 4);
    if (note_read(&n) != 1 || rd < 3 || ready < 3 || write(ready, "r", 1) != 1) return 1;
    close(ready);
    char w = 0, c;
    while (!g_term) {
        const ssize_t k = read(rd, &c, 1);
        if (k == 1) { w = c; if (c == 'L' || c == 'C') return 0; }
        else if (k == 0 || errno != EINTR) break;
    }
    if (w != 'X') {  /* gone without a word: at a shutdown the guard is ended a moment later as well, and that is no failure of the new version */
        const char *e = test_getenv("FFD_UPDATE_TEST_WAIT");  /* TEST: tenths of a second instead of 2 seconds */
        for (int i = e ? atoi(e) : 20; i > 0 && !g_term; i--) { const struct timespec t = {0, 100000000}; nanosleep(&t, NULL); }
        if (g_term) return 0;
    }
    if (note_read(&n) != 1 || n.step != SWAP || bound(&n) != NEW) return 0;  /* it has lived in a second start meanwhile */
    rt_log("update: version %s %s: going back to %s\n", n.to, w == 'X' ? "crashed" : "ended without a word", n.from);
    if (!go_back(&n)) return 1;
    signal(SIGTERM, SIG_DFL); signal(SIGINT, SIG_DFL); signal(SIGHUP, SIG_DFL); signal(SIGPIPE, SIG_DFL);
    close(rd);
    start(-1);
    return 1;
}
static int guard_start(int *write_end) {  /* the old program, from the side folder; 1 = it stands at the pipe */
    int p[2], q[2], n = 0;
    char prog[P + 32], a[16], b[16], c = 0;
    if (pipe2(p, O_CLOEXEC)) return 0;
    if (pipe2(q, O_CLOEXEC)) { close(p[0]); close(p[1]); return 0; }
    snprintf(prog, sizeof prog, "%s/ffd", g_side); snprintf(a, sizeof a, "%d", p[0]); snprintf(b, sizeof b, "%d", q[1]);
    while (g_argv && g_argv[n]) n++;
    char **av = calloc((size_t)n + 6, sizeof *av);
    if (!av || !g_env) { free(av); return 0; }
    av[0] = n ? g_argv[0] : prog; av[1] = "--update-guard"; av[2] = g_game; av[3] = a; av[4] = b;
    for (int i = 1; i < n; i++) av[4 + i] = g_argv[i];
    fflush(NULL);
    only_ours();
    if (g_cwd[0] && chdir(g_cwd)) {}
    const pid_t k = fork();
    if (!k) {  /* twice, so that the game has no child it does not know */
        if (fork()) _exit(0);
        fcntl(p[0], F_SETFD, 0); fcntl(q[1], F_SETFD, 0);
        execve(prog, av, g_env);
        _exit(1);
    }
    if (k > 0) while (waitpid(k, NULL, 0) < 0 && errno == EINTR) {}
    free(av);
    close(p[0]); close(q[1]);
    ssize_t r;
    while ((r = read(q[0], &c, 1)) < 0 && errno == EINTR) {}
    close(q[0]);
    if (k < 0 || r != 1) { close(p[1]); return 0; }
    *write_end = p[1];
    return 1;
}
/* GAME is the new version, not proven yet: a guard, then the new version in this process. Comes back only when it did not work: 1 = GAME is the old version
 * again (and could not be started either), 0 = GAME is still the new one */
static int start_guarded(const note_t *n, int alone_too) {
    int w = -1;
    if (guard_start(&w)) {
        cut(4);
        start(w);
        if (write(w, "C", 1) != 1) {}  /* (the guard has nothing to do: this process goes back itself) */
        close(w);
    } else { rt_log("update: no guard\n"); if (alone_too) return 0; }
    if (!go_back(n)) return 0;
    start(-1);
    return 1;
}
static void share(void) { for (int i = 0; i < 50 && flock(g_lock, LOCK_SH | LOCK_NB) && errno == EWOULDBLOCK; i++) { const struct timespec t = {0, 10000000}; nanosleep(&t, NULL); } }  /* (the whole lock is held for a moment only) */
static void lock(void) { if (places() && g_lock < 0 && (g_lock = open(g_game, O_RDONLY | O_DIRECTORY | O_CLOEXEC)) >= 0) share(); }
static int alone(void) {  /* 1 = no second game runs from this folder. Each start holds a shared lock on it; asking for the whole one may lose the shared one, so take it again */
    if (g_lock < 0) return 1;
    const int ok = !flock(g_lock, LOCK_EX | LOCK_NB) || errno != EWOULDBLOCK;  /* (a disk that knows no locks: go on) */
    share();
    return ok;
}

/* ---- update.h ---- */
int update_sys_start(int argc, char **argv) {
    const int rc = guard(argc, argv);
    if (rc >= 0) return rc;
    args(argc, argv);
    lock();  /* (also for a start in which update_sys_boot is not asked: under a launcher) */
    return -1;
}
/* the program and the 1.1.3 library each have a copy of this file: the pipe's number is in the process environment, which both see. It is taken out there when the
 * pipe is closed, so no copy ever writes into a number that means something else by then */
static int pipe_now(void) {
    struct stat s;
    const char *e = getenv("FFD_UPDATE_PIPE");
    const int fd = e ? atoi(e) : -1;
    return fd > 2 && !fstat(fd, &s) && S_ISFIFO(s.st_mode) && (fcntl(fd, F_GETFL) & O_ACCMODE) == O_WRONLY ? fd : -1;  /* (a program that this start opens inherits the name, not the pipe) */
}
void update_linux_word(char c) { const int fd = pipe_now(); if (fd >= 0 && write(fd, &c, 1) != 1) {} }
update_why_t update_sys_can(int64_t package) {
    char a[P + 32], b[P + 32], up[P];
    struct statvfs v;
    if (!places()) return UPDATE_NO_RIGHTS;
    char *l = list_read(g_game);
    if (!l) { rt_log("update: no files.txt beside the program: not a package of ours\n"); return UPDATE_OWN_BUILD; }
    free(l);
    struct stat s;
    if (lstat(g_game, &s) || s.st_uid != me()) { rt_log("update: the game's folder belongs to another user\n"); return UPDATE_OTHER_OWNER; }  /* (even when this one may write there: after the swap it is the side folder, and only this user's counts) */
    snprintf(up, sizeof up, "%s", g_game); *strrchr(up, '/') = 0;
    if (access(g_game, W_OK) || access(up, W_OK)) return UPDATE_NO_RIGHTS;
    snprintf(a, sizeof a, "%s.try1", g_side); snprintf(b, sizeof b, "%s.try2", g_side);
    rmdir(a); rmdir(b); rmdir(g_side);  /* empty ones only: left by a stop in the wrong moment */
    const int side = !lstat(g_side, &s), note = !lstat(g_note, &s);
    if (side || note) {
        char names[2 * 256 + 32];
        snprintf(names, sizeof names, "%.255s%s%.255s", side ? strrchr(g_side, '/') + 1 : "", side && note ? ", " : "", note ? strrchr(g_note, '/') + 1 : "");
        rt_log("update: there already, and not deleted by this game: %s\n", names);
        update_left(names);
        return UPDATE_LEFTOVERS;
    }
    /* the swap itself, with two empty folders: not every disk can do it in one step. And what this program makes must belong to this user, or it could not be told from a stranger's */
    if (mkdir(a, 0755)) return errno == ENOSPC ? UPDATE_NO_ROOM : errno == EEXIST ? UPDATE_LEFTOVERS : UPDATE_NO_RIGHTS;
    int ok = !mkdir(b, 0755);
    if (ok) { ok = !syscall(SYS_renameat2, AT_FDCWD, a, AT_FDCWD, b, EXCHANGE); if (!ok) rt_log("update: this disk can't swap two folders in one step (%s)\n", strerror(errno)); rmdir(b); }
    if (ok && (lstat(a, &s) || s.st_uid != me())) { rt_log("update: this disk gives new files to another user\n"); ok = 0; }
    rmdir(a);
    if (!ok) return UPDATE_DRIVE;
    if (!alone()) return UPDATE_SECOND_GAME;
    if (statvfs(up, &v)) return UPDATE_NO_ROOM;
    const int64_t want = package * 3 + (32 << 20) - (int64_t)v.f_bavail * (int64_t)v.f_frsize;
    if (want > 0) { update_need(want); return UPDATE_NO_ROOM; }
    return UPDATE_FINE;
}
update_why_t update_sys_unpack(const uint8_t *file, size_t len, const char *version, const atom_int *stop, atom_i64 *done) {
    char top[80];
    struct stat s;
    note_t n = {.step = UNPACK};
    if (!places() || !update_ver_newer(version, update_ver_own())) return UPDATE_WRONG_FILE;
    if (!lstat(g_side, &s) || !lstat(g_note, &s)) return UPDATE_LEFTOVERS;
    uint8_t any[16];
    if (getrandom(any, sizeof any, 0) != sizeof any) return UPDATE_DISK;
    for (int i = 0; i < 16; i++) snprintf(n.word + 2 * i, 3, "%02x", any[i]);
    snprintf(n.from, sizeof n.from, "%s", update_ver_own()); snprintf(n.to, sizeof n.to, "%s", version);
    if (!word_write(g_game, n.word, OLD) || !note_write(&n)) return errno == EACCES || errno == EROFS ? UPDATE_NO_RIGHTS : UPDATE_DISK;
    cut(1);
    snprintf(top, sizeof top, k_update_package, version); top[strlen(top) - 7] = 0;  /* (without .tar.gz) */
    update_why_t r = update_tar_unpack(file, len, top, g_side, stop, done);
    if (r != UPDATE_FINE) {  /* from 0.9.6 on the folder in the package may have no version */
        *done = 0;
        if (r == UPDATE_WRONG_FILE) r = update_tar_unpack(file, len, "FFDimensions", g_side, stop, done);
    }
    char *l = r == UPDATE_FINE ? list_read(g_side) : NULL, p[P + 32];
    snprintf(p, sizeof p, "%s/ffd", g_side);
    if (r == UPDATE_FINE && (!l || listed(l, "ffd") != 1 || access(p, X_OK))) r = UPDATE_WRONG_FILE;  /* it could not be updated or taken away later */
    free(l);
    if (r == UPDATE_FINE && !word_write(g_side, n.word, NEW)) r = UPDATE_DISK;
    if (r != UPDATE_FINE) update_sys_drop();
    return r;
}
void update_sys_drop(void) {
    note_t n;
    if (!places() || note_read(&n) != 1 || n.step != UNPACK || bound(&n) != OLD) return;
    drop_new(); note_gone();
}
update_why_t update_sys_try(const atom_int *stop) {
    char p[P + 32];
    int st = 0;
    note_t n;
    if (!places() || note_read(&n) != 1 || n.step != UNPACK || bound(&n) != OLD) return UPDATE_NOT_PASSED;
    snprintf(p, sizeof p, "%s/ffd", g_side);
    const pid_t k = fork();
    if (k < 0) return UPDATE_REFUSED;
    if (!k) { execl(p, p, "--update-check", n.to, (char *)NULL); _exit(126); }
    for (int i = 0;; i++) {
        const struct timespec t = {0, 50000000};
        const pid_t r = waitpid(k, &st, WNOHANG);
        if (r == k) break;
        if (r < 0 && errno != EINTR) return UPDATE_REFUSED;
        if (*stop || i > 2 * 60 * 20) { kill(k, SIGKILL); while (waitpid(k, &st, 0) < 0 && errno == EINTR) {} return *stop ? UPDATE_BROKEN_OFF : UPDATE_NOT_PASSED; }
        nanosleep(&t, NULL);
    }
    if (WIFEXITED(st) && WEXITSTATUS(st) == UPDATE_CHECK_GOOD) return UPDATE_FINE;
    rt_log("update: the new version's own check: %s %d\n", WIFEXITED(st) ? "exit code" : "ended by signal", WIFEXITED(st) ? WEXITSTATUS(st) : WTERMSIG(st));
    return WIFEXITED(st) && (WEXITSTATUS(st) == 126 || WEXITSTATUS(st) == 127) ? UPDATE_REFUSED : UPDATE_NOT_PASSED;  /* (126: execl above, 127: a library of the system is missing) */
}
int update_sys_check(void) {
    char p[2 * P];
    struct stat s;
    if (!places()) return 0;
    char *l = list_read(g_game);
    int ok = l != NULL;
    for (char *a = l, *e; ok && *a; a = e + 1) {
        e = strchr(a, '\n'); *e = 0;
        snprintf(p, sizeof p, "%s/%s", g_game, a);
        if (lstat(p, &s) || !S_ISREG(s.st_mode)) { rt_log("update: missing: %s\n", a); ok = 0; }
        if (ok && !strcmp(a, "libffd113.so")) {  /* as the launcher will load it */
            void *h = dlopen(p, RTLD_NOW | RTLD_LOCAL);
            if (!h) { rt_log("update: %s\n", dlerror()); ok = 0; }
            else if (!dlsym(h, ENGINE113_MAIN) || !dlsym(h, ENGINE113_SET_IMPORT)) { rt_log("update: %s lacks its entries\n", a); ok = 0; }
        }
        *e = '\n';
    }
    free(l);
    return ok;
}
int update_sys_swap(void) {  /* comes back only when nothing was swapped, or the old version stands again and could not be started either: -1 */
    note_t n;
    if (!places() || note_read(&n) != 1 || n.step != UNPACK || bound(&n) != OLD) return -1;
    if (!alone()) { rt_log("update: a second game is open\n"); update_sys_drop(); return UPDATE_STAYS(UPDATE_SECOND_GAME); }
    n.step = SWAP; n.starts = 1;
    if (!swap(&n, NEW)) { n.step = UNPACK; note_write(&n); update_sys_drop(); return -1; }
    cut(3);
    carry_all();
    if (g_lock >= 0) close(g_lock);
    g_lock = -1;
    start_guarded(&n, 0);
    return UPDATE_STAYS(UPDATE_REFUSED);  /* it was in, and nothing could be started from there */
}
static int g_watched;  /* this is the start that the note counts, not a second one beside it */
int update_sys_boot(char went_back[24]) {
    const int fd = pipe_now();
    g_watched = fd >= 0;
    note_t n;
    went_back[0] = 0;
    if (fd >= 0) { if (!fcntl(fd, F_SETFD, FD_CLOEXEC)) signal(SIGPIPE, SIG_IGN); else unsetenv("FFD_UPDATE_PIPE"); }  /* started by the step above: the end of the pipe is ours, and no child of ours gets it */
    if (!places()) return -1;
    lock();
    char w[33];
    const int have = note_read(&n);
    const char *own = update_ver_own();
    if (!have && !word_read(g_side, w)) return -1;
    /* the player started the game twice: the other one may be unpacking right now, or be the new version that has not lived yet. The note and the folder are its own */
    if (fd < 0 && !alone()) { rt_log("update: another game runs from this folder: the update is left to it\n"); return -1; }
    const int game = bound(have == 1 ? &n : NULL);
    if (!game) { rt_log("update: %s was not made by this game: left alone\n", have ? g_note : g_side); return -1; }
    if (have != 1) { rt_log("update: a note that can't be read: this version stays\n"); clear_side(&n); return -1; }
    if (n.step == UNPACK) { if (game == OLD) { drop_new(); note_gone(); } return -1; }  /* cut off before the swap */
    if (game == OLD) {  /* the old version stands here: never swapped, or back again */
        if (n.step == BACK && !update_ver_newer(own, n.to)) snprintf(went_back, 24, "%s", n.to);
        clear_side(&n);
        return -1;
    }
    if (strcmp(own, n.to)) {  /* a launcher or the player has put another version over ours: nothing to go back to */
        rt_log("update: version %s was put here by somebody else\n", own);
        if (done_write(&n)) clear_side(&n);
        return -1;
    }
    if (n.step == DONE) { if (done_write(&n)) clear_side(&n); return -1; }  /* cut off while the old one was taken away. Once more: what can be read is not always safe on the disk */
    carry_all();
    if (pipe_now() >= 0) return -1;  /* a guard stands behind this start */
    /* an unproven version, started by the player: the last start ended without a word and its guard with it (power, shutdown), or it was closed properly */
    if (n.step == BACK || (!n.closed && n.starts >= 2)) { rt_log("update: version %s never came up: going back to %s\n", n.to, n.from); if (!go_back(&n)) { snprintf(went_back, 24, "%s", n.to); return -1; } start(-1); return 1; }  /* (went_back = this very version: it could not go back, and the page says so) */
    n.starts = n.closed ? 1 : n.starts + 1; n.closed = 0;
    if (!note_write(&n)) return -1;
    if (g_lock >= 0) close(g_lock);
    g_lock = -1;
    g_watched = 1;
    return start_guarded(&n, 1) ? 1 : -1;
}
void update_sys_lives(void) {
    note_t n;
    if (!places() || note_read(&n) != 1 || strcmp(update_ver_own(), n.to) || n.step == UNPACK || bound(&n) != NEW) return;
    const int fd = pipe_now(), safe = done_write(&n);  /* first: from here on nobody goes back, also when this start ends before the guard has its word */
    if (safe) cut(10);
    update_linux_word('L');  /* also without the note: it lives, and a crash hours from now is no failed start */
    unsetenv("FFD_UPDATE_PIPE");
    if (fd >= 0) close(fd);
    if (!safe) return;
    cut(7);
    if (drop_old()) note_gone();
}
void update_sys_closing(void) {
    note_t n;
    if (!g_watched || !places() || note_read(&n) != 1 || strcmp(update_ver_own(), n.to) || n.step != SWAP || bound(&n) != NEW) return;
    n.closed = 1; note_write(&n);
    update_linux_word('C');
}
#endif
