/* The run's log in the data folder on macOS and Android (owner 12-22): what winlog.c does on Windows, the same files and the same calls
 * (winlog.h). <data folder>/logs/last-run.txt = this run's stdout + stderr (every rt_log and SDL_Log line of both engines),
 * previous-run.txt = the run before, last-crash.txt = the latest run with a crash report or a FATAL line.
 * No pipe and no thread here: stdout and stderr become streams of this process (funopen, both libcs have it) that write each piece to the
 * original descriptor, as printed, and to the file. A line is in the file when the call returns, so nothing has to be drained before
 * abort() / _exit(). A write costs a few microseconds (the page cache). Until the data folder is known the lines wait in memory. The home
 * folder is written as ~ (scrub: and what else names the player or the device); 5 MB per run (crash and FATAL lines still pass), then a note. FFD_NO_LOGFILE=1 turns it off.
 * libffd113.so (Android) has its own copy of this module, never started: it shares libc's stderr with libmain.so, and asks for the folder
 * through FFD_LOG_ACTIVE. Android's data folder is private to the app: winlog_open_folder there offers "save as" for one file with all
 * the logs in it. Not caught: what the system writes to descriptor 2 by itself (Metal, ART). */
#ifdef __ANDROID__
#define _GNU_SOURCE  /* bionic: funopen, dladdr, sigaltstack */
#define _BSD_SOURCE
#endif
#include "winlog.h"
#include "update_linux.h"
#if defined(__APPLE__) || defined(__ANDROID__)
#include <SDL3/SDL.h>
#include "hidewin.h"
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <unwind.h>
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <spawn.h>
#include <sys/ucontext.h>
#include <sys/sysctl.h>
extern char **environ;
#else
#include <jni.h>
#include <sys/system_properties.h>
#include <ucontext.h>
#include "../runtime/runtime.h"  /* rt_log */
#include "../runtime/saves.h"    /* rt_no_dialogs */
#endif

#define LOG_CAP (5u << 20)    /* as winlog.c */
#define LOG_EXTRA (1u << 20)
#define MEM_CAP (1u << 20)

typedef struct { int fd; size_t ln; char line[4096]; } stream_t;  /* fd: the original descriptor (-1: none); line: until its \n */
static stream_t g_st[2] = {{-1, 0, {0}}, {-1, 0, {0}}};
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static volatile int g_file = -1;
static char *g_mem;
static size_t g_memn, g_written;
static int g_capped, g_on;
static char g_home[1024];
static size_t g_homel;
#ifdef __APPLE__
static char g_tmp[1024];  /* the account's own temporary folder */
static size_t g_tmpl;
#endif

static void put_all(int fd, const char *s, size_t n) {
    while (n) {
        ssize_t w = write(fd, s, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return;  /* a full disk: the game goes on without its log */
        s += w; n -= (size_t)w;
    }
}
static void put_file(const char *s, size_t n, int keep) {  /* (g_mu held) */
    if (g_file < 0) {
        if (g_memn + n <= MEM_CAP && (g_mem || (g_mem = malloc(MEM_CAP)))) { memcpy(g_mem + g_memn, s, n); g_memn += n; }
        return;
    }
    if (g_written + n > LOG_CAP && !g_capped) {
        static const char note[] = "[log] 5 MB reached: from here on only crash and FATAL lines are written to this file\n";
        put_all(g_file, note, sizeof note - 1);
        g_capped = 1;
    }
    if (g_capped && (!keep || g_written + n > LOG_CAP + LOG_EXTRA)) return;
    put_all(g_file, s, n);
    g_written += n;
}
static int is_sep(char c) { return c == '/' || c == 0 || c == '"' || c == '\'' || c == ' ' || c == ';' || c == ':' || c == ')' || c == '\n'; }
/* players post these files in public issues: what names the player or the device is replaced. n2 = the length taken from s, the text for it */
static const char *scrub(const char *s, size_t n, size_t *n2) {
    if (g_homel > 3 && g_homel <= n && s[0] == '/' && !memcmp(s, g_home, g_homel) && is_sep(g_homel < n ? s[g_homel] : 0)) { *n2 = g_homel; return "~"; }
#ifdef __APPLE__
    if (g_tmpl > 3 && g_tmpl <= n && s[0] == '/' && !memcmp(s, g_tmp, g_tmpl) && is_sep(g_tmpl < n ? s[g_tmpl] : 0)) { *n2 = g_tmpl; return "$TMPDIR"; }
#else
    static const char uri[] = "content://", vol[] = "/storage/";
    if (n > sizeof uri && !memcmp(s, uri, sizeof uri - 1)) {  /* the system's file picker: file names, a cloud drive's account */
        size_t k = sizeof uri - 1;
        while (k < n && s[k] > ' ' && s[k] != '"' && s[k] != '\'' && s[k] != ')') k++;
        *n2 = k;
        return "content://(a chosen file)";
    }
    if (n >= sizeof vol - 1 + 9 && !memcmp(s, vol, sizeof vol - 1) && s[sizeof vol - 1 + 4] == '-' && is_sep(n > sizeof vol - 1 + 9 ? s[sizeof vol - 1 + 9] : 0)) {
        *n2 = sizeof vol - 1 + 9;  /* /storage/1A2B-3C4D: the memory card's own number */
        return "/storage/(card)";
    }
#endif
    return NULL;
}
static void put_line(const char *s, size_t n) {  /* one complete line */
    char out[4200];
    size_t o = 0;
    for (size_t i = 0; i < n && o < sizeof out - 32; ) {
        size_t k = 0;
        const char *t = s[i] == '/' || s[i] == 'c' ? scrub(s + i, n - i, &k) : NULL;
        if (t) { size_t l = strlen(t); memcpy(out + o, t, l); o += l; i += k; }
        else out[o++] = s[i++];
    }
    put_file(out, o, (n >= 7 && !memcmp(s, "[crash]", 7)) || (n >= 5 && !memcmp(s, "FATAL", 5)));
}
static int stream_write(void *u, const char *s, int n) {  /* funopen's write: stdio holds the stream's lock */
    stream_t *st = u;
    if (n <= 0) return 0;
    if (st->fd >= 0) put_all(st->fd, s, (size_t)n);  /* as printed */
    pthread_mutex_lock(&g_mu);
    for (int i = 0; i < n; i++) {
        st->line[st->ln++] = s[i];
        if (s[i] == '\n' || st->ln == sizeof st->line) { put_line(st->line, st->ln); st->ln = 0; }
    }
    pthread_mutex_unlock(&g_mu);
    return n;
}
int winlog_drain(int ms) {  /* nothing waits here but an unfinished line */
    (void)ms;
    if (!g_on) return 1;
    fflush(stdout); fflush(stderr);
    pthread_mutex_lock(&g_mu);
    for (int k = 0; k < 2; k++) if (g_st[k].ln) { put_line(g_st[k].line, g_st[k].ln); g_st[k].ln = 0; }
    pthread_mutex_unlock(&g_mu);
    return 1;
}
static void at_exit(void) { winlog_drain(0); }

#ifdef __APPLE__
/* SDL's own lines go to NSLog, not through stderr: the file gets a copy (Android: SDL prints them to stderr as well as to logcat) */
static SDL_LogOutputFunction g_sdl_out;
static void *g_sdl_ud;
static void SDLCALL sdl_log_out(void *u, int cat, SDL_LogPriority pri, const char *msg) {
    (void)u;
    if (g_sdl_out) g_sdl_out(g_sdl_ud, cat, pri, msg);
    char b[2200];
    int n = snprintf(b, sizeof b, "%s%s\n", pri >= SDL_LOG_PRIORITY_ERROR ? "ERROR: " : pri >= SDL_LOG_PRIORITY_WARN ? "WARN: " : "", msg);
    if (n >= (int)sizeof b) { n = (int)sizeof b - 1; b[n - 1] = '\n'; }
    pthread_mutex_lock(&g_mu);
    put_line(b, (size_t)n);
    pthread_mutex_unlock(&g_mu);
}
#endif

/* ---- the crash report. In a signal handler: only write() on the file and descriptor 2, and no lock (the crashed thread may hold it). The
 * handlers before (Android's debuggerd: the tombstone in logcat; macOS: the system's crash report) still get the crash */
static const int k_sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGABRT};
#define NSIGS (sizeof k_sigs / sizeof k_sigs[0])
static struct sigaction g_old[NSIGS];
static char g_build[160];
static void crash_put(const char *s, size_t n) {
    if (g_st[1].fd >= 0) put_all(g_st[1].fd, s, n);
    if (g_file >= 0) put_all(g_file, s, n);
}
static void crash_printf(const char *fmt, ...) {
    char b[600];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (n > 0) crash_put(b, (size_t)n < sizeof b ? (size_t)n : sizeof b - 1);
}
static void crash_where(const char *what, uintptr_t pc) {  /* module + offset (llvm-addr2line / atos on the build's symbols) */
    Dl_info di;
    if (pc && dladdr((void *)pc, &di) && di.dli_fname) {
        const char *b = strrchr(di.dli_fname, '/');
        crash_printf("[crash] %s %s+0x%llx%s%s\n", what, b ? b + 1 : di.dli_fname, (unsigned long long)(pc - (uintptr_t)di.dli_fbase), di.dli_sname ? " " : "", di.dli_sname ? di.dli_sname : "");
    } else crash_printf("[crash] %s 0x%llx\n", what, (unsigned long long)pc);
}
typedef struct { int n; } walk_t;
static _Unwind_Reason_Code walk(struct _Unwind_Context *c, void *u) {
    walk_t *w = u;
    uintptr_t pc = _Unwind_GetIP(c);
    if (!pc) return _URC_END_OF_STACK;
    crash_where("  from", pc);
    return ++w->n < 32 ? _URC_NO_REASON : _URC_END_OF_STACK;
}
static void crash(int sig, siginfo_t *si, void *uc) {
    static volatile sig_atomic_t once;
    size_t k = 0;
    while (k < NSIGS && k_sigs[k] != sig) k++;
    if (!once) {
        once = 1;
#if defined(__linux__) && !defined(__ANDROID__)
        update_linux_word('X');  /* a new version that has not lived yet: its guard goes back at once */
#endif
        const char *g = getenv("FFD_LOG_GAME");
        for (int i = 0; i < 2; i++) if (g_st[i].ln && g_file >= 0) { put_all(g_file, g_st[i].line, g_st[i].ln); put_all(g_file, "\n", 1); }
        crash_printf("[crash] FFDimensions %s, game %s\n", g_build, g && *g ? g : "1.2.0");
        crash_printf("[crash] signal %d (%s) code %d address %p\n", sig, sig == SIGSEGV ? "SIGSEGV" : sig == SIGBUS ? "SIGBUS" : sig == SIGABRT ? "SIGABRT" : sig == SIGILL ? "SIGILL" : sig == SIGFPE ? "SIGFPE" : "SIGTRAP",
                     si ? si->si_code : 0, si ? si->si_addr : NULL);
#if defined(__aarch64__) && defined(__APPLE__)
        if (uc) { ucontext_t *c = uc; crash_where("at", (uintptr_t)__darwin_arm_thread_state64_get_pc(c->uc_mcontext->__ss)); crash_where("lr", (uintptr_t)__darwin_arm_thread_state64_get_lr(c->uc_mcontext->__ss)); }
#elif defined(__aarch64__)
        if (uc) { ucontext_t *c = uc; crash_where("at", (uintptr_t)c->uc_mcontext.pc); crash_where("lr", (uintptr_t)c->uc_mcontext.regs[30]); }
#else
        (void)uc;
#endif
        walk_t w = {0};
        _Unwind_Backtrace(walk, &w);
    }
    if (k < NSIGS) sigaction(sig, &g_old[k], NULL);  /* the handler before; returning runs the faulting instruction again: its turn */
    if (sig == SIGABRT || (si && si->si_code <= 0)) raise(sig);  /* (sent, not a fault: it would not come again) */
}
static void crash_install(void) {
    static char stack[65536];  /* a stack overflow has no room for the handler (this thread's; the others keep what the system gave them) */
    stack_t have, ss = {.ss_sp = stack, .ss_size = sizeof stack, .ss_flags = 0};
    if (sigaltstack(NULL, &have) == 0 && (have.ss_flags & SS_DISABLE)) sigaltstack(&ss, NULL);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = crash;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    for (size_t i = 0; i < NSIGS; i++) sigaction(k_sigs[i], &sa, &g_old[i]);
}

/* the version and build number the app was packaged with; "dev" outside a package */
#ifdef __APPLE__
static int bundle_str(CFStringRef key, char *out, size_t n) {
    CFBundleRef b = CFBundleGetMainBundle();
    CFTypeRef v = b ? CFBundleGetValueForInfoDictionaryKey(b, key) : NULL;
    return v && CFGetTypeID(v) == CFStringGetTypeID() && CFStringGetCString((CFStringRef)v, out, (CFIndex)n, kCFStringEncodingUTF8);
}
static void app_version(char *ver, size_t vn, char *num, size_t nn) {
    if (!bundle_str(CFSTR("CFBundleShortVersionString"), ver, vn)) snprintf(ver, vn, "dev");
    if (!bundle_str(kCFBundleVersionKey, num, nn)) snprintf(num, nn, "dev");
}
#else
static void app_version(char *ver, size_t vn, char *num, size_t nn) {  /* context.getPackageManager().getPackageInfo(getPackageName(), 0) */
    snprintf(ver, vn, "dev"); snprintf(num, nn, "dev");
    JNIEnv *e = SDL_GetAndroidJNIEnv();
    if (!e || (*e)->PushLocalFrame(e, 16) != 0) return;
    jobject ctx = SDL_GetAndroidActivity();
    if (ctx) {
        jclass cc = (*e)->GetObjectClass(e, ctx);
        jobject pm = (*e)->CallObjectMethod(e, ctx, (*e)->GetMethodID(e, cc, "getPackageManager", "()Landroid/content/pm/PackageManager;"));
        jobject name = (*e)->CallObjectMethod(e, ctx, (*e)->GetMethodID(e, cc, "getPackageName", "()Ljava/lang/String;"));
        jobject pi = pm && name ? (*e)->CallObjectMethod(e, pm, (*e)->GetMethodID(e, (*e)->GetObjectClass(e, pm), "getPackageInfo",
                                                         "(Ljava/lang/String;I)Landroid/content/pm/PackageInfo;"), name, 0) : NULL;
        if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); pi = NULL; }
        if (pi) {
            jclass pc = (*e)->GetObjectClass(e, pi);
            jstring v = (*e)->GetObjectField(e, pi, (*e)->GetFieldID(e, pc, "versionName", "Ljava/lang/String;"));
            const char *u = v ? (*e)->GetStringUTFChars(e, v, NULL) : NULL;
            if (u) { snprintf(ver, vn, "%s", u); (*e)->ReleaseStringUTFChars(e, v, u); }
            snprintf(num, nn, "%d", (int)(*e)->GetIntField(e, pi, (*e)->GetFieldID(e, pc, "versionCode", "I")));
        }
    }
    (*e)->PopLocalFrame(e, NULL);
}
#endif

void winlog_start(void) {
    if (g_on) return;
    const char *off = getenv("FFD_NO_LOGFILE");
    if (off && *off && *off != '0') return;
    const char *h = getenv("HOME");
    if (h && h[0] == '/' && strlen(h) < sizeof g_home) { strcpy(g_home, h); g_homel = strlen(g_home); while (g_homel > 1 && g_home[g_homel - 1] == '/') g_homel--; }
#ifdef __APPLE__
    const char *t0 = getenv("TMPDIR");
    if (t0 && t0[0] == '/' && strlen(t0) < sizeof g_tmp) { strcpy(g_tmp, t0); g_tmpl = strlen(g_tmp); while (g_tmpl > 1 && g_tmp[g_tmpl - 1] == '/') g_tmpl--; }
#endif
    fflush(stdout); fflush(stderr);
    FILE *f[2];
    for (int k = 0; k < 2; k++) {
        f[k] = funopen(&g_st[k], NULL, stream_write, NULL, NULL);
        if (!f[k]) return;
    }
    for (int k = 0; k < 2; k++) g_st[k].fd = fcntl(k ? STDERR_FILENO : STDOUT_FILENO, F_DUPFD_CLOEXEC, 3);  /* -1: closed, then only the file */
    setvbuf(f[0], NULL, _IOLBF, 0);
    setvbuf(f[1], NULL, _IONBF, 0);
    stdout = f[0]; stderr = f[1];
    g_on = 1;
    setenv("FFD_LOG_ACTIVE", "1", 1);
    char ver[64], num[32];
    app_version(ver, sizeof ver, num, sizeof num);
    snprintf(g_build, sizeof g_build, "%s (build %s)", ver, num);
#ifdef __APPLE__
    SDL_GetLogOutputFunction(&g_sdl_out, &g_sdl_ud);
    SDL_SetLogOutputFunction(sdl_log_out, NULL);
#endif
    atexit(at_exit);
    crash_install();
    char when[64] = "", os[128] = "?";
    time_t t = time(NULL);
    struct tm tmv;
    if (localtime_r(&t, &tmv)) strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", &tmv);
#ifdef __APPLE__
    char v[64] = "", m[64] = "";
    size_t n = sizeof v;
    sysctlbyname("kern.osproductversion", v, &n, NULL, 0);
    n = sizeof m;
    sysctlbyname("hw.model", m, &n, NULL, 0);
    snprintf(os, sizeof os, "macOS %s, %s", v, m);
#else
    char v[PROP_VALUE_MAX] = "", b[PROP_VALUE_MAX] = "", m[PROP_VALUE_MAX] = "";
    __system_property_get("ro.build.version.release", v);
    __system_property_get("ro.product.brand", b);
    __system_property_get("ro.product.model", m);
    snprintf(os, sizeof os, "Android %.20s, %.40s %.40s", v, b, m);
#endif
    fprintf(stderr, "FFDimensions %s, %s, started %s\n", g_build, os, when);
}

static int has_crash(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char b[1024];
    int hit = 0, start = 1;
    while (!hit && fgets(b, sizeof b, f)) {
        if (start) hit = !strncmp(b, "[crash]", 7) || !strncmp(b, "FATAL", 5);
        start = strchr(b, '\n') != NULL;
    }
    fclose(f);
    return hit;
}
static int copy_into(FILE *to, const char *from) {
    FILE *f = fopen(from, "rb");
    if (!f) return 0;
    char b[16384];
    size_t n;
    while ((n = fread(b, 1, sizeof b, f)) > 0) fwrite(b, 1, n, to);
    fclose(f);
    return 1;
}
static void names(const char *root, char last[1400], char prev[1400], char crashed[1400]) {
    snprintf(last, 1400, "%s/logs/last-run.txt", root);
    snprintf(prev, 1400, "%s/logs/previous-run.txt", root);
    snprintf(crashed, 1400, "%s/logs/last-crash.txt", root);
}
void winlog_dir(const char *root) {
    if (!g_on || !root || !*root) return;
    char dir[1400], last[1400], prev[1400], crashed[1400];
    pthread_mutex_lock(&g_mu);
    if (g_file >= 0) { pthread_mutex_unlock(&g_mu); return; }
    snprintf(dir, sizeof dir, "%s/logs", root);
    names(root, last, prev, crashed);
    mkdir(dir, 0755);
    if (has_crash(last)) { FILE *to = fopen(crashed, "wb"); if (to) { copy_into(to, last); fclose(to); } }
    rename(last, prev);
    int fd = open(last, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0644);
    g_file = fd;
    if (fd >= 0 && g_memn) put_file(g_mem, g_memn, 0);
    free(g_mem); g_mem = NULL; g_memn = 0;
    pthread_mutex_unlock(&g_mu);
}
int winlog_folder(char *out, size_t n, const char *root) {
    const char *on = getenv("FFD_LOG_ACTIVE");
    if (!root || !*root || !(g_on || (on && *on == '1'))) return 0;
    snprintf(out, n, "%s/logs", root);
    return 1;
}
#ifdef __APPLE__
int winlog_open_folder(const char *root) {  /* Finder */
    char p[1400];
    if (!winlog_folder(p, sizeof p, root)) return 0;
    mkdir(p, 0755);
    char *av[] = {"open", p, NULL};
    pid_t pid;
    return posix_spawn(&pid, "/usr/bin/open", NULL, NULL, av, environ) == 0;
}
#else
/* one text file: the last crashed run first, then the run before, then this one (a crash is in the run before when the player comes here) */
static int write_all(const char *root, const char *path) {
    char last[1400], prev[1400], crashed[1400];
    names(root, last, prev, crashed);
    winlog_drain(0);
    FILE *to = fopen(path, "wb");
    if (!to) return -1;
    const struct { const char *title, *from; } part[] = {{"The last crashed run", crashed}, {"The run before this one", prev}, {"This run", last}};
    for (int i = 0; i < 3; i++) {
        fprintf(to, "%s==================== %s ====================\n", i ? "\n" : "", part[i].title);
        if (!copy_into(to, part[i].from)) fprintf(to, "(none)\n");
    }
    int bad = ferror(to);
    return fclose(to) || bad ? -1 : 0;
}
static void drop_input(void) {  /* as import.c dlg_drain: only input; quit, window and pad connect / disconnect events stay for the game's loop */
    SDL_FlushEvents(SDL_EVENT_KEY_DOWN, SDL_EVENT_MOUSE_REMOVED);
    SDL_FlushEvents(SDL_EVENT_FINGER_DOWN, SDL_EVENT_FINGER_CANCELED);
    SDL_FlushEvents(SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_JOYSTICK_BUTTON_UP);
    SDL_FlushEvents(SDL_EVENT_GAMEPAD_AXIS_MOTION, SDL_EVENT_GAMEPAD_BUTTON_UP);
}
typedef struct { volatile int done; char path[2048]; } save_as_t;
static void SDLCALL save_as_cb(void *u, const char *const *list, int filter) {
    (void)filter;
    save_as_t *d = u;
    if (list && list[0]) snprintf(d->path, sizeof d->path, "%s", list[0]);
    d->done = 1;
}
int winlog_open_folder(const char *root) {
    char p[1400];
    if (!winlog_folder(p, sizeof p, root)) return 0;
    snprintf(p, sizeof p, "%s/logs/ffd-log.txt", root);
    if (write_all(root, p)) return 0;
    save_as_t d = {0, {0}};
    const char *pick = getenv("FFD_SAVE_PICK");  /* tests, as import.c: the place, without the dialog */
    if (pick && *pick) snprintf(d.path, sizeof d.path, "%s", pick);
    else if (!rt_no_dialogs()) {
        static const SDL_DialogFileFilter f[] = {{"Text", "txt"}};
        SDL_ShowSaveFileDialog(save_as_cb, &d, NULL, f, 1, "ffd-log.txt");
        while (!d.done) { SDL_PumpEvents(); drop_input(); SDL_Delay(30); }  /* the game is paused in F1 */
    }
    int ok = 1;
    if (d.path[0]) {  /* (else: closed without a place) a content:// address of the system's picker, or a path */
        FILE *r = fopen(p, "rb");
        SDL_IOStream *io = SDL_IOFromFile(d.path, "wb");
        char b[16384];
        size_t n;
        ok = r && io;
        while (ok && (n = fread(b, 1, sizeof b, r)) > 0) ok = SDL_WriteIO(io, b, n) == n;
        if (io && !SDL_CloseIO(io)) ok = 0;
        if (r) fclose(r);
        rt_log("log file: %s\n", ok ? "saved where the player chose" : SDL_GetError());
    }
    remove(p);
    return !ok ? 0 : d.path[0] ? 1 : 2;
}
#endif
#endif
