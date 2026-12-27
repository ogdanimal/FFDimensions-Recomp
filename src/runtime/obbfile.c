/* The game's main.obb kept open between reads (W 12-27, the stops at a map change): both games open it anew for every single file they read, 20 times and more for a
 * map, and on Windows, where an antivirus program looks at each opening, that took 6 to 7 ms of one picture. A file that is closed is laid aside here and handed
 * out again, from its start, at the next opening. Two at once get one each, so nobody shares a position.
 * Replaced meanwhile (an import): who replaces or removes it calls obbfile_let_go first, as Windows refuses that while a file is open. To be sure, its size and
 * time of change are looked at too, once a second at most: on Windows that look alone takes 0.2 ms, 20 times in the picture that loads a map. */
#ifdef _WIN32
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <fcntl.h>
#endif
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "obbfile.h"
#include "testhooks.h"

enum { KEPT = 4, LENT = 16, PATH_N = 1400 };
enum { LOOK_MS = 1000 };
typedef struct { char path[PATH_N]; uint64_t size, time, seen; } file_id;  /* seen: when its size and time were looked at, ms */
static struct { FILE *f; file_id id; } g_kept[KEPT], g_lent[LENT];  /* laid aside; handed out (what does not fit in is closed as ever) */
static int g_off;
static unsigned g_round;  /* obbfile_let_go: what was handed out before it is not laid aside any more */
static unsigned g_lent_round[LENT];
static atomic_flag g_lock = ATOMIC_FLAG_INIT;
static void lock(void) { while (atomic_flag_test_and_set_explicit(&g_lock, memory_order_acquire)) {} }
static void unlock(void) { atomic_flag_clear_explicit(&g_lock, memory_order_release); }

static uint64_t now_ms(void) {
#ifdef _WIN32
    return GetTickCount64();
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
#endif
}
static int id_of(file_id *d, const char *path) {
    if (strlen(path) >= sizeof d->path) return 0;
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &a)) return 0;
    d->size = (uint64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow;
    d->time = (uint64_t)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
#else
    struct stat st;
    if (stat(path, &st) != 0) return 0;
    d->size = (uint64_t)st.st_size ^ (uint64_t)st.st_ino << 40;
#ifdef __APPLE__
    d->time = (uint64_t)st.st_mtimespec.tv_sec * 1000000000u + (uint64_t)st.st_mtimespec.tv_nsec;
#else
    d->time = (uint64_t)st.st_mtim.tv_sec * 1000000000u + (uint64_t)st.st_mtim.tv_nsec;
#endif
#endif
    strcpy(d->path, path);
    d->seen = now_ms();
    return 1;
}
static FILE *open_new(const char *path) {  /* not handed down to a program this one starts (the game opening itself again) */
#ifdef _WIN32
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return fopen(path, "rb");  /* (its errno for the caller) */
    const int fd = _open_osfhandle((intptr_t)h, _O_RDONLY | _O_BINARY | _O_NOINHERIT);
    if (fd < 0) { CloseHandle(h); return fopen(path, "rb"); }
    FILE *f = _fdopen(fd, "rb");
    if (!f) _close(fd);
    return f;
#else
    FILE *f = fopen(path, "rb");
    if (f) fcntl(fileno(f), F_SETFD, FD_CLOEXEC);
    return f;
#endif
}
FILE *obbfile_open(const char *path) {
    static atomic_int off;  /* TEST FFD_TEST_NO_OBBKEEP: opened anew each time, as before */
    if (!atomic_load(&off)) atomic_store(&off, test_getenv("FFD_TEST_NO_OBBKEEP") ? 2 : 1);
    file_id id;
    if (atomic_load(&off) == 2) return fopen(path, "rb");
    FILE *f = NULL, *old[KEPT];
    int n = 0;
    const uint64_t now = now_ms();
    lock();
    unsigned round = g_round;
    for (int i = 0; i < KEPT && !f; i++) {
        if (!g_kept[i].f || now - g_kept[i].id.seen >= LOOK_MS || strcmp(g_kept[i].id.path, path)) continue;
        f = g_kept[i].f; id = g_kept[i].id;
        g_kept[i].f = NULL;
    }
    unlock();
    if (!f) {
        if (!id_of(&id, path)) return fopen(path, "rb");
        lock();
        round = g_round;
        for (int i = 0; i < KEPT; i++) {
            if (!g_kept[i].f || strcmp(g_kept[i].id.path, path)) continue;
            const int same = g_kept[i].id.size == id.size && g_kept[i].id.time == id.time;
            if (same && f) continue;
            if (same) f = g_kept[i].f; else old[n++] = g_kept[i].f;
            g_kept[i].f = NULL;
        }
        unlock();
        while (n) fclose(old[--n]);
    }
    if (f && fseek(f, 0, SEEK_SET) != 0) { fclose(f); f = NULL; }
    if (f) clearerr(f); else f = open_new(path);
    if (!f) return NULL;
    lock();
    for (int i = 0; i < LENT; i++) if (!g_lent[i].f) { g_lent[i].f = f; g_lent[i].id = id; g_lent_round[i] = round; break; }
    unlock();
    return f;
}
int obbfile_close(FILE *f) {
    int kept = 0;
    lock();
    for (int i = 0; i < LENT; i++) {
        if (g_lent[i].f != f) continue;
        for (int k = 0; k < KEPT && !kept && !g_off && g_lent_round[i] == g_round && !ferror(f); k++) if (!g_kept[k].f) { g_kept[k].f = f; g_kept[k].id = g_lent[i].id; kept = 1; }
        g_lent[i].f = NULL;
        break;
    }
    unlock();
    return kept ? 0 : fclose(f);
}
static void let_go(int no_more) {
    FILE *old[KEPT];
    int n = 0;
    lock();
    g_round++;
    g_off |= no_more;
    for (int i = 0; i < KEPT; i++) if (g_kept[i].f) { old[n++] = g_kept[i].f; g_kept[i].f = NULL; }
    unlock();
    while (n) fclose(old[--n]);
}
void obbfile_let_go(void) { let_go(0); }
void obbfile_no_more(void) { let_go(1); }
