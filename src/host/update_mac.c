/* The update on macOS (update.h's last part). Test: tools/mac/updmac-test.py
 *
 * Beside the player's X.app lies, only while something is under way, a hidden folder of ours:
 *   .X.app.update/X.app      before the swap the new version, unpacked and checked; after it the old one, whole, for the way back
 *   .X.app.update/note.txt   from, to, step, how often the new one was started without a sign of life, and the numbers (inode) of both apps and both programs
 *
 * Whoever can write beside the game could lay such a folder there. So it counts only when it and its note belong to this user and are no links, and when the numbers
 * in the note are those of what really lies here: an archive the player unpacks can't know which numbers its files get, and another account can't make files of ours.
 * Any other folder is left alone, whole; the update then takes the next name (.X.app.update2). See mine(), side().
 *
 * ONE step changes what a player starts: renamex_np(RENAME_SWAP) gives the two apps each other's name. There is no moment without an app. A disk that
 * can't do it gets no update (UPDATE_DRIVE).
 *
 * After the swap the old program is started from the hidden folder as the guard: no window, no Dock icon, it only reads a pipe. Then this process becomes
 * the new version (reopen_mac.c: the same process, so the same Dock icon and the focus). The new one says R "I run", L "I live", C "I'm closing". The pipe
 * closed without L or C = gone: the guard swaps back at once and opens the old one. There is no time limit, and the guard never ends anybody. When the
 * guard went, too (power cut), the note decides at the next start: once allowed, twice in a row = back.
 *
 * Every running game holds a shared lock on its own program file, the one that updates holds it alone: that finds a second game, and leaves no trace.
 * Tried first with toy apps (M 12-29): swap and execv in /Applications and elsewhere, the guard, `open -n` after a crash. */
#ifdef __APPLE__
#include "update.h"
#include "update_ver.h"
#include "datadir.h"
#include "hidewin.h"
#include "reopen.h"
#include "../runtime/testhooks.h"
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <crt_externs.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <libproc.h>
#include <mach-o/dyld.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

int stbi_zlib_decode_noheader_buffer(char *obuffer, int olen, const char *ibuffer, int ilen);  /* stb_image's inflate; the implementation is in jni.c */

const char k_update_package[] = "FFDimensions-macos-arm64-v%s.zip";
enum { MOST_SWAPS = 3 };  /* of one note: there, back, and back once more when the power went between the count and the step. Then nothing is swapped any more, whatever the reason */
enum { P = 1400, ZIP_FILES = 200, ZIP_BYTES = 400000000 };
enum { UNPACK, SWAP, LIVES, BACK, UNDO, STEPS };  /* the note's step. SWAP: also "swapped, not proven yet": whose program runs tells which */
static const char *const k_step[STEPS] = {"unpack", "swap", "lives", "back", "undo"};
typedef struct { char from[UPDATE_VER], to[UPDATE_VER]; int step, starts, swaps; uint64_t dir[2], prog[2]; } note_t;  /* swaps: counted before each one. The numbers: [0] the old one, [1] the new one */

static char g_app[P], g_in[200];  /* the player's app; the program in it ("/Contents/MacOS/ffd") */
static char g_base[P], g_side[P], g_other[P];  /* the hidden folder without and with its number, the app in it */
static int g_hidden;                /* this program runs from the hidden folder */
static int g_lock = -1, g_alone;    /* our program file; how often it is locked for us alone (g_mx) */
static pthread_mutex_t g_mx = PTHREAD_RECURSIVE_MUTEX_INITIALIZER;  /* the job's thread and the one that clears up */
static char **g_argv, **g_env;      /* as the start came, without our own names and reopen's */
static int g_hand;                  /* the swap is done: what this process becomes takes the pipe over */

static void say(const char *f, ...) {
    va_list a;
    va_start(a, f);
    fputs("update: ", stderr);
    vfprintf(stderr, f, a);
    fputc('\n', stderr);
    fflush(stderr);
    va_end(a);
}
static void step(int n) {  /* TEST: the program is gone right after step n, as with a power cut */
    const char *e = test_getenv("FFD_TEST_UPDATE_STOP");
    if (e && atoi(e) == n) { say("TEST: stopped after step %d", n); kill(getpid(), SIGKILL); }
}
static int there(const char *p) { struct stat s; return lstat(p, &s) == 0; }
static int plain_dir(const char *p) { struct stat s; return lstat(p, &s) == 0 && S_ISDIR(s.st_mode); }
static update_why_t why_of(int e) { return e == ENOSPC || e == EDQUOT ? UPDATE_NO_ROOM : e == EACCES || e == EPERM || e == EROFS ? UPDATE_NO_RIGHTS : UPDATE_DISK; }
static int away(const char *p) {  /* a file or a whole folder; a link goes itself, never what it points to. 1 = nothing is there any more */
    struct stat s;
    char q[P];
    if (lstat(p, &s)) return errno == ENOENT;
    if (!S_ISDIR(s.st_mode)) { const int gone = !unlink(p); step(15); return gone; }
    for (int again = 0; again < 3; again++) {  /* (a folder read while it empties may leave one out) */
        DIR *d = opendir(p);
        if (!d) return 0;
        for (struct dirent *e; (e = readdir(d));) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..") && snprintf(q, sizeof q, "%s/%s", p, e->d_name) < P) away(q);
        closedir(d);
        if (!rmdir(p)) return 1;
    }
    return 0;
}

/* ---- where we are ---- */
static int init(void) {
    static int done;
    char exe[P], t[P];
    uint32_t n = sizeof t;
    if (done) return done > 0;
    done = -1;
    /* the app may have been renamed while it runs: the system knows where to */
    if ((_NSGetExecutablePath(t, &n) || !realpath(t, exe)) && proc_pidpath(getpid(), exe, sizeof exe) <= 0) return 0;
    char *in = strstr(exe, ".app/Contents/MacOS/");
    for (char *q = in; q && (q = strstr(q + 1, ".app/Contents/MacOS/"));) in = q;
    if (!in || strlen(in + 4) >= sizeof g_in || strlen(exe) > P - 300) return 0;  /* started without an app around it: an own build */
    strcpy(g_in, in + 4);
    in[4] = 0;
    char *leaf = strrchr(exe, '/');
    if (!leaf || leaf == exe) return 0;
    *leaf++ = 0;  /* exe: the folder the app lies in */
    char own[P];
    snprintf(own, sizeof own, "/.%s.update", leaf);
    char *in_side = strrchr(exe, '/');
    if (in_side && !strncmp(in_side, own, strlen(own)) && strspn(in_side + strlen(own), "23456789") == strlen(in_side + strlen(own))) { g_hidden = 1; snprintf(g_side, sizeof g_side, "%s", exe); *in_side = 0; }
    snprintf(g_app, sizeof g_app, "%s/%s", exe, leaf);
    snprintf(g_base, sizeof g_base, "%s%s", exe, own);
    if (!g_hidden) strcpy(g_side, g_base);
    snprintf(g_other, sizeof g_other, "%s/%s", g_side, leaf);
    done = 1;
    return 1;
}
static const char *prog(const char *app) { static char p[P + 200]; snprintf(p, sizeof p, "%s%s", app, g_in); return p; }

/* the program file's lock. The 1.1.3 engine has its own copy of this file in the same process: one process, one lock, so its number goes through the environment */
static void hold(void) {
    char t[60];
    int pid, fd;
    const char *e = getenv("FFD_UPDATE_LOCK");
    if (g_lock >= 0) return;
    if (e && sscanf(e, "%d:%d", &pid, &fd) == 2 && pid == getpid()) { g_lock = fd; return; }
    if ((g_lock = open(prog(g_app), O_RDONLY | O_CLOEXEC)) < 0) return;
    if (flock(g_lock, LOCK_SH | LOCK_NB)) say("no lock on the program: %s", strerror(errno));  /* (somebody updates it right now) */
    snprintf(t, sizeof t, "%d:%d", getpid(), g_lock);
    setenv("FFD_UPDATE_LOCK", t, 1);
}
/* 1 = the player's app is the program that runs here. A game that still runs when another one has updated finds another file under its name; its lock is worth nothing then */
static int ours(void) {
    struct proc_regionwithpathinfo i;
    struct stat s;
    if (test_getenv("FFD_TEST_UPDATE_FOREIGN")) return 0;  /* (TEST: a drive whose numbers never fit) */
    if (proc_pidinfo(getpid(), PROC_PIDREGIONPATHINFO, (uint64_t)(uintptr_t)&ours, &i, sizeof i) != (int)sizeof i || !i.prp_vip.vip_vi.vi_stat.vst_ino) return 1;  /* (the system doesn't tell) */
    return stat(prog(g_app), &s) == 0 && (uint32_t)s.st_dev == i.prp_vip.vip_vi.vi_stat.vst_dev && s.st_ino == i.prp_vip.vip_vi.vi_stat.vst_ino;
}
static void unlock(void) { if (g_alone && !--g_alone) flock(g_lock, LOCK_SH | LOCK_NB); pthread_mutex_unlock(&g_mx); }
static int lock(void) {  /* 0: errno EWOULDBLOCK = another game runs, or this one is an older one. Each 1 needs its unlock(), on the same thread */
    pthread_mutex_lock(&g_mx);
    if (g_alone) { g_alone++; return 1; }
    hold();
    int e = 0;
    if (!ours()) { say("another version has come in since this one was started"); e = EWOULDBLOCK; }
    else if (g_lock < 0) e = errno;
    else if (flock(g_lock, LOCK_EX | LOCK_NB)) { e = errno; flock(g_lock, LOCK_SH | LOCK_NB); }
    if (!e) { g_alone = 1; return 1; }
    pthread_mutex_unlock(&g_mx);
    errno = e;
    return 0;
}

/* ---- the note ---- */
static const char k_head[] = "FFDimensions update\n";
static uint64_t number(const char *p) { struct stat s; return lstat(p, &s) || S_ISLNK(s.st_mode) ? 0 : s.st_ino; }
static int note_read(note_t *n) {  /* 1 = a note of this user's, in a folder of this user's that nobody else can write to */
    char p[P + 20], t[400], st[16];
    unsigned long long k[4];
    char end[8];
    struct stat s;
    memset(n, 0, sizeof *n);
    if (lstat(g_side, &s) || !S_ISDIR(s.st_mode) || s.st_uid != geteuid() || (s.st_mode & 022)) return 0;
    snprintf(p, sizeof p, "%s/note.txt", g_side);
    const int f = open(p, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (f < 0) return 0;
    const int own = !fstat(f, &s) && S_ISREG(s.st_mode) && s.st_uid == geteuid() && s.st_nlink == 1;
    const ssize_t m = own ? read(f, t, sizeof t - 1) : -1;
    close(f);
    if (m < 0) return 0;
    t[m] = 0;
    if (strncmp(t, k_head, sizeof k_head - 1) || sscanf(t + sizeof k_head - 1, "from=%23[0-9.]\nto=%23[0-9.]\nstep=%15[a-z]\nstarts=%d\napps=%llu %llu\nprograms=%llu %llu\nswaps=%d\n%7s", n->from, n->to, st, &n->starts, k, k + 1, k + 2, k + 3, &n->swaps, end) != 10 || strcmp(end, "end") ||
        !update_ver_ok(n->from) || !update_ver_ok(n->to)) return 0;
    for (int i = 0; i < 2; i++) { n->dir[i] = k[i]; n->prog[i] = k[2 + i]; }
    for (n->step = 0; n->step < STEPS && strcmp(st, k_step[n->step]); n->step++) {}
    return n->step < STEPS;
}
static int is(const char *p, uint64_t number_of) { return (number_of && number(p) == number_of) || test_getenv("FFD_TEST_UPDATE_BLIND"); }  /* (TEST: as if the numbers told nothing. The count of swaps must end it) */
static int mine(const char *p, const note_t *n) { return is(p, n->dir[0]) || is(p, n->dir[1]); }
/* the hidden folder of an update this app began: 1, with its note. Else 0, and g_side is a name nobody uses ("" = none left) */
static int side(note_t *n) {
    char going[P + 20], first[P] = "";
    for (int i = 1; i < 10; i++) {
        if (!g_hidden) snprintf(g_side, sizeof g_side, i > 1 ? "%s%d" : "%s", g_base, i);
        snprintf(g_other, sizeof g_other, "%s%s", g_side, strrchr(g_app, '/'));
        snprintf(going, sizeof going, "%s/going", g_side);
        if (note_read(n) && (!there(g_other) || mine(g_other, n)) && (!there(going) || mine(going, n)) && (there(g_other) || there(going) || mine(g_app, n))) return 1;
        if (g_hidden) break;
        rmdir(g_other); rmdir(g_side);  /* (stopped before the note: both are empty. Anything in them, and they stay) */
        if (!first[0] && !there(g_side)) strcpy(first, g_side);
    }
    if (!g_hidden) { strcpy(g_side, first); snprintf(g_other, sizeof g_other, "%s%s", g_side, strrchr(g_app, '/')); }
    memset(n, 0, sizeof *n);
    return 0;
}
/* the way back is there: the old app and its program lie in the hidden folder, and the player's app is still what the update put there. A launcher that has replaced it, also
 * with the same version, has ended the matter */
static int can_go_back(const note_t *n) {
    char q[P + 200];
    snprintf(q, sizeof q, "%s", prog(g_other));
    return is(g_other, n->dir[0]) && is(q, n->prog[0]) && is(g_app, n->dir[1]) && is(prog(g_app), n->prog[1]);
}
static int note_write(const note_t *n) {  /* on the disk, with everything written before it, when this returns 1 */
    char p[P + 20], q[P + 20], t[400];
    const int k = snprintf(t, sizeof t, "%sfrom=%s\nto=%s\nstep=%s\nstarts=%d\napps=%llu %llu\nprograms=%llu %llu\nswaps=%d\nend\n", k_head, n->from, n->to, k_step[n->step], n->starts,
                           (unsigned long long)n->dir[0], (unsigned long long)n->dir[1], (unsigned long long)n->prog[0], (unsigned long long)n->prog[1], n->swaps);
    snprintf(p, sizeof p, "%s/note.txt", g_side);
    snprintf(q, sizeof q, "%s/note.tmp", g_side);
    unlink(q);
    const int f = open(q, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (f < 0) return 0;
    const int ok = write(f, t, (size_t)k) == k && (fcntl(f, F_FULLFSYNC) == 0 || fsync(f) == 0);
    if (close(f) || !ok || rename(q, p)) { const int e = errno; unlink(q); errno = e; return 0; }
    return 1;
}
/* an app on its way out has this name (side() has seen that it is ours), also when a deletion was stopped half-way */
static int going_away(void) {
    char p[P + 20];
    snprintf(p, sizeof p, "%s/going", g_side);
    return away(p);
}
static void side_away(void) {  /* the app in it went first. What isn't ours keeps the folder there */
    char p[P + 20];
    going_away();
    snprintf(p, sizeof p, "%s/note.tmp", g_side); unlink(p);
    snprintf(p, sizeof p, "%s/note.txt", g_side); unlink(p);
    snprintf(p, sizeof p, "%s/.DS_Store", g_side); unlink(p);
    if (rmdir(g_side) && errno != ENOENT) say("%s: what is left in it isn't ours, it stays", g_side);
}

/* ---- an app's signature: every file is the one it was packed with, and none was added ---- */
static int sound(const char *app, char id[120]) {
    CFURLRef u = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)app, (CFIndex)strlen(app), true);
    SecStaticCodeRef c = NULL;
    CFDictionaryRef d = NULL;
    id[0] = 0;
    int ok = u && SecStaticCodeCreateWithPath(u, kSecCSDefaultFlags, &c) == errSecSuccess && SecStaticCodeCheckValidity(c, kSecCSStrictValidate | kSecCSCheckAllArchitectures, NULL) == errSecSuccess &&
             SecCodeCopySigningInformation(c, kSecCSDefaultFlags, &d) == errSecSuccess;
    CFStringRef s = ok ? CFDictionaryGetValue(d, kSecCodeInfoIdentifier) : NULL;
    ok = s && CFStringGetCString(s, id, 120, kCFStringEncodingUTF8);
    if (d) CFRelease(d);
    if (c) CFRelease(c);
    if (u) CFRelease(u);
    return ok;
}
/* an app holds Contents and nothing else. What lies beside it isn't ours (RecompLauncher keeps a game's data there when the player gave it the app itself): it goes along
 * into the app that stays, never over something */
static void carry(void) {
    char a[P + 300], b[P + 300];
    DIR *d = opendir(g_other);
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || !strcasecmp(e->d_name, "Contents")) continue;
        snprintf(a, sizeof a, "%s/%s", g_other, e->d_name);
        snprintf(b, sizeof b, "%s/%s", g_app, e->d_name);
        if (renamex_np(a, b, RENAME_EXCL)) say("%s stays: %s", a, strerror(errno)); else say("%s moved along", e->d_name);
    }
    closedir(d);
}
/* the app in the hidden folder goes. One that isn't as we packed it holds something of the player's: it stays, beside the game, under a name that says what it is */
static int clear_other(const note_t *n) {
    const int half = n->step == UNPACK;  /* it was never whole */
    char id[120], to[P + 60];
    if (!going_away()) return 0;
    if (!there(g_other)) return 1;
    if (!mine(g_other, n)) return 0;
    if (!half) carry();
    if (half || sound(g_other, id)) {
        snprintf(to, sizeof to, "%s/going", g_side);
        if (rename(g_other, to)) return 0;
        step(14);
        return going_away();
    }
    const int k = (int)strlen(g_app) - 4;
    const char *version = is(g_other, n->dir[0]) ? n->from : n->to;
    for (int i = 1; i < 100; i++) {
        if (i == 1) snprintf(to, sizeof to, "%.*s %s.app", k, g_app, version); else snprintf(to, sizeof to, "%.*s %s (%d).app", k, g_app, version, i);
        if (renamex_np(g_other, to, RENAME_EXCL)) { if (errno == EEXIST) continue; break; }
        say("%s has been changed by somebody: it is now %s", version, to);
        return 1;
    }
    return 0;
}

/* ---- can it be done here? ---- */
static update_why_t no_name(void) {  /* all nine names are taken by what isn't ours. Finder doesn't show them (Cmd + Shift + . does), so the page names them */
    char t[2 * P];
    const char *b = strrchr(g_base, '/') + 1;
    snprintf(t, sizeof t, "%s to %s9", b, b);
    say("no free name beside the game for the new version: %s", t);
    update_left(t);
    return UPDATE_LEFTOVERS;
}
update_why_t update_sys_can(int64_t package_size) {
    char a[P + 20], b[P + 20], dir[P];
    struct statfs fs;
    if (!init() || g_hidden) return UPDATE_NO_RIGHTS;
    if (strstr(g_app, "/AppTranslocation/")) return UPDATE_HIDDEN_COPY;  /* macOS runs a downloaded app from a copy until it has been moved once */
    snprintf(dir, sizeof dir, "%s", g_app);
    *strrchr(dir, '/') = 0;
    if (statfs(g_app, &fs) || (fs.f_flags & MNT_RDONLY)) return UPDATE_NO_RIGHTS;  /* (started from the disk image) */
    if (access(dir[0] ? dir : "/", W_OK) || access(g_app, W_OK)) return UPDATE_NO_RIGHTS;
    if (!lock()) return errno == EWOULDBLOCK ? UPDATE_SECOND_GAME : UPDATE_DRIVE;
    update_why_t r = UPDATE_FINE;
    snprintf(a, sizeof a, "%s.try1", g_base);
    snprintf(b, sizeof b, "%s.try2", g_base);
    rmdir(a); rmdir(b);
    if (mkdir(a, 0755) || mkdir(b, 0755)) r = why_of(errno);
    else if (renamex_np(a, b, RENAME_SWAP) || test_getenv("FFD_TEST_UPDATE_NOSWAP")) r = UPDATE_DRIVE;
    rmdir(a); rmdir(b);
    const long long room = datadir_free_bytes(dir[0] ? dir : "/");
    if (r == UPDATE_FINE && room >= 0 && room < package_size * 3 + 50000000) { update_need(package_size * 3 + 50000000 - room); r = UPDATE_NO_ROOM; }
    note_t n;
    if (r == UPDATE_FINE && !side(&n) && !g_side[0]) r = no_name();
    unlock();
    return r;
}

/* ---- the zip, from memory: ours are plain ones without a comment, so anything unusual is no package of ours ---- */
static uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }
static uint32_t crc_of(const uint8_t *d, size_t n) {
    static uint32_t tab[256];
    uint32_t c = ~0u;
    if (!tab[1]) for (uint32_t i = 256; i--;) { uint32_t v = i; for (int k = 0; k < 8; k++) v = v >> 1 ^ (v & 1 ? 0xedb88320u : 0); tab[i] = v; }
    while (n--) c = tab[(c ^ *d++) & 255] ^ c >> 8;
    return ~c;
}
typedef struct { char name[208]; const uint8_t *data; uint32_t csize, usize, crc; int packed, runs; } ent_t;
/* the files of the app in it, their names from "Contents/" on. The archive: one folder, in it FFDimensions.app and a few texts (they stay out). -1 = refused */
static int read_list(const uint8_t *z, size_t len, ent_t *e) {
    static const char k_app[] = "FFDimensions.app/";
    char top[208] = "";
    size_t ntop = 0;
    if (len < 22 || len > 0x7fffffff) return -1;
    const uint8_t *end = z + len - 22;
    if (le32(end) != 0x06054b50 || le16(end + 20) || le16(end + 4) || le16(end + 6) || le16(end + 8) != le16(end + 10)) return -1;
    const uint32_t n = le16(end + 10), size = le32(end + 12), off = le32(end + 16);
    if (!n || n > ZIP_FILES || off > len - 22 || size != len - 22 - off) return -1;
    const uint8_t *p = z + off;
    int64_t all = 0;
    int k = 0;
    for (uint32_t i = 0; i < n; i++) {
        if (end - p < 46 || le32(p) != 0x02014b50) return -1;
        const uint32_t flags = le16(p + 8), how = le16(p + 10), csize = le32(p + 20), usize = le32(p + 24), crc = le32(p + 16), nn = le16(p + 28), nx = le16(p + 30), nc = le16(p + 32), mode = le16(p + 40), at = le32(p + 42);
        const uint32_t kind = mode & S_IFMT;
        char name[416];
        if ((flags & ~0x0808u) || (how && how != 8) || nn < 2 || nn >= sizeof name || (size_t)(end - p) < 46u + nn + nx + nc) return -1;
        if (kind && kind != S_IFREG && kind != S_IFDIR) return -1;  /* a link, a device */
        memcpy(name, p + 46, nn); name[nn] = 0;
        if (strlen(name) != nn) return -1;
        const uint8_t *next = p + 46 + nn + nx + nc;
        const int folder = name[nn - 1] == '/';
        if (folder) name[nn - 1] = 0;
        if (!update_name_ok(name)) return -1;
        if (!ntop) { ntop = strcspn(name, "/"); if (ntop + 1 >= sizeof top) return -1; memcpy(top, name, ntop); }
        if (strncmp(name, top, ntop) || (name[ntop] && name[ntop] != '/')) return -1;
        if (folder || !name[ntop]) { if (!folder || usize) return -1; p = next; continue; }  /* a folder is made when a file needs it */
        if (at > off || off - at < 30 || le32(z + at) != 0x04034b50 || le16(z + at + 26) != nn || memcmp(z + at + 30, p + 46, nn)) return -1;
        const uint64_t from = (uint64_t)at + 30 + nn + le16(z + at + 28);
        if (from + csize > off || (!how && csize != usize) || (all += usize) > ZIP_BYTES) return -1;
        const char *own = name + ntop + 1;
        p = next;
        if (strncmp(own, k_app, sizeof k_app - 1)) { if (strchr(own, '/')) return -1; continue; }
        own += sizeof k_app - 1;
        if (strncmp(own, "Contents/", 9) || strlen(own) >= sizeof e->name) return -1;
        for (int j = 0; j < k; j++) if (!strcasecmp(e[j].name, own)) return -1;  /* the same name twice, also in other letters */
        strcpy(e[k].name, own);
        e[k].data = z + from; e[k].csize = csize; e[k].usize = usize; e[k].crc = crc; e[k].packed = how == 8; e[k].runs = (mode & 0111) != 0;
        k++;
    }
    return p == end ? k : -1;
}
static update_why_t put(const char *name, const uint8_t *d, size_t n, int runs, const atom_int *stop, atom_i64 *done, double share) {
    char p[P + 220];
    snprintf(p, sizeof p, "%s/%s", g_other, name);
    for (char *s = p + strlen(g_other); (s = strchr(s + 1, '/'));) { *s = 0; if (mkdir(p, 0755) && errno != EEXIST) return why_of(errno); *s = '/'; }
    const int f = open(p, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, runs ? 0755 : 0644);
    if (f < 0) return why_of(errno);
    update_why_t r = UPDATE_FINE;
    for (size_t at = 0; at < n && r == UPDATE_FINE;) {
        const size_t k = n - at < 1 << 20 ? n - at : 1 << 20;
        ssize_t w = 0;
        if (*stop) r = UPDATE_BROKEN_OFF;
        else if ((w = write(f, d + at, k)) <= 0) { if (errno == EINTR && w < 0) continue; r = why_of(errno); }
        else { at += (size_t)w; *done += (int64_t)((double)w * share); }
    }
    if (r == UPDATE_FINE && fsync(f)) r = why_of(errno);
    if (close(f) && r == UPDATE_FINE) r = why_of(errno);
    return r;
}
static update_why_t unpack(const uint8_t *file, size_t len, const atom_int *stop, atom_i64 *done) {
    ent_t *e = calloc(ZIP_FILES, sizeof *e);
    int64_t all = 1;
    int main_there = 0;
    char id[120], own[120];
    if (!e) return UPDATE_DISK;
    const int n = read_list(file, len, e);
    for (int i = 0; i < n; i++) { all += e[i].usize; main_there |= e[i].runs && !strcmp(e[i].name, g_in + 1); }  /* (the same program name: reopen_mac.c starts that) */
    update_why_t r = n > 0 && main_there ? UPDATE_FINE : UPDATE_WRONG_FILE;
    for (int i = 0; i < n && r == UPDATE_FINE; i++) {
        uint8_t *u = NULL;
        const uint8_t *d = e[i].data;
        if (*stop) { r = UPDATE_BROKEN_OFF; break; }
        if (e[i].packed) {
            if (!(u = malloc((size_t)e[i].usize + 1))) { r = UPDATE_DISK; break; }
            if (stbi_zlib_decode_noheader_buffer((char *)u, (int)e[i].usize, (const char *)d, (int)e[i].csize) != (int)e[i].usize) r = UPDATE_WRONG_FILE;
            d = u;
        }
        if (r == UPDATE_FINE && crc_of(d, e[i].usize) != e[i].crc) r = UPDATE_WRONG_FILE;
        if (r == UPDATE_FINE) r = put(e[i].name, d, e[i].usize, e[i].runs, stop, done, (double)len / (double)all);
        free(u);
    }
    free(e);
    if (r == UPDATE_FINE && (!sound(g_other, id) || (sound(g_app, own) && strcmp(id, own)))) { say("the new app's signature doesn't fit"); r = UPDATE_WRONG_FILE; }
    if (r == UPDATE_FINE) *done = (int64_t)len;
    return r;
}
void update_sys_drop(void) {
    note_t n;
    if (!init() || g_hidden || !lock()) return;
    if (side(&n) && n.step == UNPACK && clear_other(&n)) side_away();  /* past unpacking: the swap's own business */
    unlock();
}
update_why_t update_sys_unpack(const uint8_t *file, size_t len, const char *version, const atom_int *stop, atom_i64 *done) {
    note_t n;
    *done = 0;
    if (!init() || g_hidden) return UPDATE_NO_RIGHTS;
    if (!update_ver_newer(version, update_ver_own())) return UPDATE_WRONG_FILE;
    if (!lock()) return UPDATE_SECOND_GAME;
    if (side(&n) && n.step != UNPACK) {  /* an earlier one isn't cleared up yet */
        if (n.step == SWAP || n.step == BACK) { unlock(); return UPDATE_SECOND_GAME; }
        if (clear_other(&n)) side_away();  /* (it only waits for that) */
    }
    update_sys_drop();
    if (side(&n) || !g_side[0]) { unlock(); return no_name(); }
    if (mkdir(g_side, 0700)) { const update_why_t r = why_of(errno); unlock(); return r; }
    int e = mkdir(g_other, 0755) ? errno : 0;
    snprintf(n.from, sizeof n.from, "%s", update_ver_own());
    snprintf(n.to, sizeof n.to, "%s", version);
    n.step = UNPACK; n.dir[0] = number(g_app); n.dir[1] = number(g_other);
    if (!e && !note_write(&n)) e = errno;
    if (e) { rmdir(g_other); side_away(); unlock(); return why_of(e); }
    step(1);
    const update_why_t r = unpack(file, len, stop, done);
    step(2);
    unlock();
    if (r != UPDATE_FINE) update_sys_drop();
    return r;
}

/* ---- starting programs ---- */
extern char **environ;
static char **env_with(char **from, const char *extra) {  /* without our own names and reopen's (the tests' stay); `extra` may be NULL */
    int n = 0, k = 0;
    while (from && from[n]) n++;
    char **o = calloc((size_t)n + 2, sizeof *o);
    if (!o) return NULL;
    for (int i = 0; i < n; i++) if ((strncmp(from[i], "FFD_UPDATE", 10) || !strncmp(from[i], "FFD_UPDATE_TEST", 15)) && strncmp(from[i], "FFD_REOPEN", 10)) o[k++] = from[i];
    if (extra) o[k] = (char *)extra;
    return o;
}
/* a program of its own session with nothing of ours open but stderr and `keep` (-1 = none). 0 = not started */
static pid_t start(const char *exe, char *const argv[], const char *extra, int keep) {
    posix_spawnattr_t at;
    posix_spawn_file_actions_t fa;
    pid_t pid = 0;
    char **env = env_with(g_env ? g_env : environ, extra);  /* (as our own start came: this process has added its own meanwhile) */
    if (!env) return 0;
    posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSID | POSIX_SPAWN_CLOEXEC_DEFAULT);
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addinherit_np(&fa, 2);
    if (keep >= 0) posix_spawn_file_actions_addinherit_np(&fa, keep);
    const int e = posix_spawn(&pid, exe, &fa, &at, argv, env);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    free(env);
    if (e) { say("%s can't be started: %s", exe, strerror(e)); return 0; }
    return pid;
}
update_why_t update_sys_try(const atom_int *stop) {
    note_t n;
    int st = 0;
    char exe[P + 200] = "";
    if (!init() || !lock()) return UPDATE_REFUSED;
    if (side(&n) && n.step == UNPACK && is(g_other, n.dir[1])) snprintf(exe, sizeof exe, "%s", prog(g_other));
    unlock();
    if (!exe[0]) return UPDATE_REFUSED;
    const pid_t pid = start(exe, (char *[]){exe, "--update-check", n.to, NULL}, "FFD_UPDATE_TRY=1", -1);
    if (!pid) return UPDATE_REFUSED;
    update_why_t r = UPDATE_FINE;
    for (int i = 0;; i++) {  /* two minutes; it is our own check and nothing has changed yet */
        const pid_t w = waitpid(pid, &st, WNOHANG);
        if (w == pid || (w < 0 && errno != EINTR)) break;
        if (*stop || i > 1200) { r = *stop ? UPDATE_BROKEN_OFF : UPDATE_NOT_PASSED; kill(pid, SIGKILL); waitpid(pid, &st, 0); break; }
        usleep(100000);
    }
    if (r == UPDATE_FINE && (!WIFEXITED(st) || WEXITSTATUS(st) != UPDATE_CHECK_GOOD)) { say("the new version's own check: %s %d", WIFSIGNALED(st) ? "signal" : "code", WIFSIGNALED(st) ? WTERMSIG(st) : WEXITSTATUS(st)); r = WIFSIGNALED(st) && WTERMSIG(st) == SIGKILL ? UPDATE_REFUSED : UPDATE_NOT_PASSED; }  /* (macOS kills a program it does not accept) */
    step(3);
    return r;
}
int update_sys_check(void) {  /* --update-check, in the new version: the frameworks and SDL are loaded when we get here, the 1.1.3 engine is in the program; now the files */
    char p[P + 60], id[120];
    if (!init()) return 0;
    const char *own = g_hidden ? g_other : g_app;
    snprintf(p, sizeof p, "%s/Contents/Resources/fonts/NotoSans-Regular.ttf", own);
    return access(p, R_OK) == 0 && sound(own, id);
}

/* ---- the swap, the guard, the way back ---- */
/* THE step: the two apps change names */
static int swap(void) {
    if (!plain_dir(g_other) || !plain_dir(g_app)) { say("an app is missing"); return 0; }
    if (test_getenv("FFD_TEST_UPDATE_REFUSE")) return 0;
    if (renamex_np(g_other, g_app, RENAME_SWAP)) { say("the swap: %s", strerror(errno)); return 0; }
    return 1;
}
/* before every swap back: counted and on the disk, or there is none */
static int count_back(note_t *n) {
    if (n->swaps >= MOST_SWAPS) { say("swapped %d times already: what is there stays", n->swaps); return 0; }
    n->swaps++;
    n->step = BACK;
    if (note_write(n)) return 1;
    say("the note can't be written: %s", strerror(errno));
    return 0;
}
static void failed_box(void) {
    static const char t[] = "The update didn't work, and the old version couldn't be put back.\n\nPlease get the game again from its GitHub page:\ngithub.com/ogdanimal/FFDimensions-Recomp\n\nYour saves are not affected.";
    CFOptionFlags r;
    say("the old version can't be put back");
    if (getenv("FFD_NO_DIALOGS") || hidewin_kept("a message box")) return;
    CFStringRef s = CFStringCreateWithCString(NULL, t, kCFStringEncodingUTF8);
    CFUserNotificationDisplayAlert(0, kCFUserNotificationStopAlertLevel, NULL, NULL, NULL, CFSTR("Final Fantasy Dimensions"), s, CFSTR("OK"), NULL, NULL, &r);
    if (s) CFRelease(s);
}
/* the old program, from the hidden folder, watches this process through a pipe. Its end for us goes into FFD_UPDATE_WORDS, for this process and what it becomes */
static int guard_start(void) {
    int p[2];
    char g[40], w[40], exe[P + 200];
    if (test_getenv("FFD_TEST_UPDATE_NOGUARD")) return 0;
    if (pipe(p)) return 0;
    fcntl(p[1], F_SETFD, FD_CLOEXEC);  /* only we hold it: when we are gone, it is closed */
    fcntl(p[1], F_SETNOSIGPIPE, 1);
    snprintf(g, sizeof g, "FFD_UPDATE_GUARD=%d", p[0]);
    snprintf(exe, sizeof exe, "%s", prog(g_other));
    enum { MOST = 60 };
    char *av[MOST + 3] = {exe, "--update-guard"};  /* our own arguments behind it: the way back opens the old version with them */
    for (int i = 1, k = 2; g_argv && g_argv[0] && g_argv[i] && i < MOST; i++) av[k++] = g_argv[i];
    const pid_t pid = start(exe, av, g, p[0]);
    close(p[0]);
    if (!pid) { close(p[1]); return 0; }
    snprintf(w, sizeof w, "%d:%d", p[1], (int)pid);
    setenv("FFD_UPDATE_WORDS", w, 1);
    return 1;
}
static int guard(int fd) {  /* this is the old program; no window system, nothing of the game */
    note_t n;
    char c;
    signal(SIGPIPE, SIG_IGN);  /* (stderr may be a pipe whose reader has gone) */
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    for (;;) {
        const ssize_t r = read(fd, &c, 1);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        if (c == 'L' || c == 'C') return 0;
    }
    sleep(2);  /* logging out ends us, too: nobody's fault, the next start counts it */
    if (!side(&n) || n.step != SWAP) return 0;
    if (!can_go_back(&n)) { say("%s isn't there any more: what is there stays", n.to); return 0; }  /* (a launcher or the player was faster) */
    const int f = open(prog(g_app), O_RDONLY | O_CLOEXEC);
    if (f >= 0 && flock(f, LOCK_EX | LOCK_NB) && errno == EWOULDBLOCK) { say("%s runs a second time: it stays", n.to); return 0; }  /* the player started it twice. If that one dies, too, the next start counts it. (else ours until we are gone) */
    say("%s ended without a sign of life: back to %s", n.to, n.from);
    if (!count_back(&n)) { failed_box(); return 1; }
    step(10);
    if (!swap()) { failed_box(); return 1; }
    step(11);
    char exe[P + 200];
    snprintf(exe, sizeof exe, "%s", prog(g_app));
    if (test_getenv("FFD_TEST_UPDATE_DIRECT")) { if (g_env) execve(exe, g_argv, g_env); return 1; }
    /* -n: within a moment after a crash a plain `open` does nothing (M 12-29, 0 of 6; with -n 6 of 6) */
    int st = 0;
    enum { MOST = 60 };
    char *av[4 + 2 * MOST + MOST] = {"open", "-n"};  /* (it starts with neither our arguments nor our environment: what is ours goes along) */
    int k = 2;
    for (int i = 0, m = 0; g_env && g_env[i] && m < MOST; i++) if (!strncmp(g_env[i], "FFD_", 4)) { av[k++] = "--env"; av[k++] = g_env[i]; m++; }
    av[k++] = g_app;
    if (g_argv && g_argv[0] && g_argv[1]) { av[k++] = "--args"; for (int i = 1; g_argv[i] && i < MOST; i++) av[k++] = g_argv[i]; }
    const pid_t pid = start("/usr/bin/open", av, NULL, -1);
    if (pid) while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    if (!pid || st) say("the old version isn't open again (%d)", st);  /* (it is in its place: the player opens it) */
    return 0;
}
int update_sys_swap(void) {
    note_t n;
    if (!init() || g_hidden) return -1;
    if (!lock()) return errno == EWOULDBLOCK ? UPDATE_STAYS(UPDATE_SECOND_GAME) : -1;
    if (!side(&n) || n.step != UNPACK || strcmp(n.from, update_ver_own()) || !is(g_app, n.dir[0]) || !is(g_other, n.dir[1])) { say("nothing to swap"); unlock(); return -1; }
    n.step = SWAP; n.starts = 1; n.swaps = 1; n.prog[0] = number(prog(g_app)); n.prog[1] = number(prog(g_other));
    int ok = note_write(&n);
    step(4);
    if (ok && (ok = swap()) && !can_go_back(&n)) { say("somebody has changed the apps meanwhile"); ok = 0; swap(); }  /* looked at again before anything is started */
    step(5);
    /* without a guard nobody would put the old one back if the new one ended before its first line: no guard, no update */
    if (ok && !(g_hand = guard_start())) { say("no guard: back to %s", n.from); if (swap()) ok = 0; }  /* (that swap refused: the new one is there, and the note decides at its next start) */
    if (!ok) {  /* the player's app is the old one still: the core opens it again and says so; that start clears up */
        say("nothing has been changed");
        n.step = UNPACK;
        note_write(&n);
        unlock();
        return -1;
    }
    say("%s -> %s", n.from, n.to);
    step(6);
    char t[8];
    if (!reopen_env("FFD_REOPEN_ASK", t, sizeof t)) setenv("FFD_REOPEN_ASK", "1", 1);
    return reopen_now(0);  /* the program of g_app, whichever it is now. It comes back only when that can't be opened: then the pipe closes with us */
}

/* ---- the new version's words ---- */
static int words(int *pid) {
    int fd;
    const char *e = getenv("FFD_UPDATE_WORDS");
    return e && sscanf(e, "%d:%d", &fd, pid) == 2 && fd > 2 && fcntl(fd, F_GETFD) >= 0 ? fd : -1;
}
int update_mac_hand(char *env, size_t n) {  /* for reopen_mac.c: our end of the pipe stays open for the next program; its number, env = how that one finds it. -1 = none */
    int pid;
    const int fd = g_hand ? words(&pid) : -1;
    if (fd >= 0) snprintf(env, n, "FFD_UPDATE_WORDS=%d:%d", fd, pid);
    return fd;
}
/* this start is the one the note counts (not a second one beside it). In the environment for the 1.1.3 engine's copy of this file */
static void counted(void) { char t[20]; snprintf(t, sizeof t, "%d", getpid()); setenv("FFD_UPDATE_COUNTED", t, 1); }
static int is_counted(void) { const char *e = getenv("FFD_UPDATE_COUNTED"); return e && atoi(e) == getpid(); }
static void word(char c) {
    int pid;
    const int fd = words(&pid);
    if (fd >= 0) while (write(fd, &c, 1) < 0 && errno == EINTR) {}
}
/* 1 = the note on the disk says that this version lives: only then the old one may go */
static int note_lives(void) {
    note_t n;
    if (!side(&n) || strcmp(n.to, update_ver_own()) || (n.step != SWAP && n.step != LIVES)) return 0;
    if (n.step == LIVES) return 1;
    n.step = LIVES;
    if (note_write(&n)) { say("%s lives", n.to); return 1; }
    say("%s lives, but the note can't be written (%s): the old version stays", n.to, strerror(errno));
    return 0;
}
static void *clear_old(void *noted) {  /* on its own thread: the title goes on meanwhile. Stopped half-way: the next start goes on. NULL: the note couldn't be written yet */
    note_t n;
    int pid, st, ok = noted != NULL;
    if (words(&pid) >= 0) waitpid(pid, &st, 0);  /* the guard has read its L and goes; it is our child */
    for (int i = 0; i < 5 && !ok; i++) { sleep(1u << i); if (lock()) { ok = note_lives(); unlock(); } }  /* (1, 2, 4, 8, 16 seconds; after that the next start) */
    if (ok && lock()) { if (side(&n) && n.step == LIVES && clear_other(&n)) { step(8); side_away(); } unlock(); }
    return NULL;
}
void update_sys_lives(void) {
    static int once;
    note_t n;
    pthread_t t;
    if (once++ || !init() || g_hidden) return;
    const int it = side(&n) && n.step == SWAP && !strcmp(n.to, update_ver_own());
    const int noted = it && note_lives();  /* before the word: with the guard gone the note must know it */
    word('L');
    if (it) step(7);
    if (it && !pthread_create(&t, NULL, clear_old, noted ? &once : NULL)) pthread_detach(t);
}
void update_sys_closing(void) {
    note_t n;
    if (!init() || g_hidden) return;
    if (pthread_mutex_trylock(&g_mx)) return word('C');  /* (the old app is being cleared away: this one lives) */
    if (is_counted() && side(&n) && n.step == SWAP && n.starts && !strcmp(n.to, update_ver_own())) { n.starts = 0; note_write(&n); }
    pthread_mutex_unlock(&g_mx);
    word('C');
}

/* ---- the very first thing in each start ---- */
/* the app that lies there now, in this process instead of us. Once: is it still not that one then (a drive that gives a file another number each time), the game starts as it is */
static void open_that_one(int again) {
    char exe[P + 200];
    snprintf(exe, sizeof exe, "%s", prog(g_app));
    if (again) { say("the program that runs isn't the one that lies there, also after another start: it plays, without updates"); return; }
    char **e = env_with(g_env, "FFD_UPDATE_AGAIN=1");
    if (e) execve(exe, g_argv, e);
}
static int back(note_t *n) {  /* the new version itself goes back: it swaps and becomes the old one. -1 = it could not: go on */
    int ok = count_back(n);
    if (ok) say("back to %s", n->from);
    step(10);
    if (!ok || !swap()) {  /* the player knows it now; what is there starts, and this is over */
        failed_box();
        n->step = LIVES;
        note_write(n);
        return -1;
    }
    step(11);
    char exe[P + 200];
    snprintf(exe, sizeof exe, "%s", prog(g_app));
    if (g_argv && g_env) execve(exe, g_argv, g_env);
    say("the old version doesn't start: %s", strerror(errno));
    return 1;
}
int update_sys_start(int argc, char **argv) {  /* also in a launcher's start, which never asks update_sys_boot: the lock, so no other game updates under its feet */
    (void)argc; (void)argv;  /* (the guard comes through update_sys_boot, FFD_UPDATE_GUARD; reopen_mac.c keeps the arguments) */
    if (getenv("FFD_UPDATE_GUARD") || getenv("FFD_UPDATE_TRY") || !init() || g_hidden) return -1;
    unsetenv("FFD_UPDATE_LOCK");  /* (another process's) */
    hold();
    return -1;
}
int update_sys_boot(char went_back[24]) {
    const char *e = getenv("FFD_UPDATE_GUARD");
    note_t n;
    int pid, fd;
    went_back[0] = 0;
    if (e) {
        fd = atoi(e);
        unsetenv("FFD_UPDATE_GUARD");
        g_env = env_with(environ, NULL); g_argv = *_NSGetArgv();
        if (g_argv[0] && g_argv[1]) { g_argv[1] = g_argv[0]; g_argv++; }  /* (without "--update-guard") */
        return init() && g_hidden ? guard(fd) : 0;
    }
    if (getenv("FFD_UPDATE_TRY") || !init()) return -1;
    if (!g_env) { g_env = env_with(environ, NULL); g_argv = *_NSGetArgv(); }
    const int again = getenv("FFD_UPDATE_AGAIN") != NULL;
    unsetenv("FFD_UPDATE_AGAIN");
    if (g_hidden) { open_that_one(again); return -1; }  /* somebody opened the app in the hidden folder: the real one, please */
    if ((fd = words(&pid)) >= 0) {  /* somebody watches this start */
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        fcntl(fd, F_SETNOSIGPIPE, 1);
        counted();
        word('R');
        return -1;
    }
    unsetenv("FFD_UPDATE_WORDS");
    /* somebody updates it right now: wait, then the program that lies there is started, not the one this process still is */
    for (int i = 0; i < 50 && g_lock >= 0 && flock(g_lock, LOCK_SH | LOCK_NB) && errno == EWOULDBLOCK; i++) usleep(100000);
    if (!ours()) { if (!again) say("another version has come in: that one opens"); open_that_one(again); }
    if (!side(&n) || !lock()) return -1;  /* nothing to do; or a second game runs */
    const char *own = update_ver_own();
    if (!strcmp(own, n.to) && (n.step == SWAP || n.step == BACK || n.step == UNDO) && can_go_back(&n)) {  /* the new one, not proven */
        if (n.step != SWAP || n.starts >= 2) { const int rc = back(&n); if (rc >= 0) return rc; snprintf(went_back, 24, "%s", own); }  /* (-1: refused. This one plays, and the title's page says so) */
        else { n.starts++; note_write(&n); counted(); if (guard_start()) word('R'); }
    } else {  /* nothing was swapped, it lives, it is back, or a launcher or the player has put another app here: what lies in the hidden folder goes */
        const int from = !strcmp(own, n.from);
        if (from && n.step == BACK) { snprintf(went_back, 24, "%s", n.to); n.step = UNDO; note_write(&n); }
        if (from) step(12);
        if (clear_other(&n)) side_away();
        if (!from) step(13);
    }
    unlock();
    return -1;
}
#endif
