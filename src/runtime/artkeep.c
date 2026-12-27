/* Unpacked pictures kept in memory (W 12-27, the stops at a map change): a map loads 18 to 24 sheets, and unpacking them again on each return to a map took 10 to
 * 20 ms of one picture. What is kept is the picture as it comes out of the PNG. Who shows which picture, and all work on it (colours, single chips, edges), happens
 * every time as before, on a copy.
 * A sheet is found by its file's path, size and time of change; the game's own pictures by all their packed bytes (a run with Dimensional Shuffle changes them).
 * The oldest go first; at most 64 MB, less on a device with little memory (limit_bytes). One store per engine (ffd, ffd113). */
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "artkeep.h"
#include "testhooks.h"
#include "../third_party/stb/stb_image.h"

void rt_log(const char *fmt, ...);  /* each engine defines it */

typedef struct pic { struct pic *prev, *next; char *path; uint8_t *bytes, *px; uint64_t size, time, hash; size_t room; int w, h, refs, kept; } pic_t;
static pic_t *g_first, *g_last;  /* the one used last comes first */
static size_t g_room;
static unsigned g_round;
static atomic_flag g_lock = ATOMIC_FLAG_INIT;  /* held for a look through the list, never while a file is read or a picture unpacked */
static void lock(void) { while (atomic_flag_test_and_set_explicit(&g_lock, memory_order_acquire)) {} }
static void unlock(void) { atomic_flag_clear_explicit(&g_lock, memory_order_release); }

static size_t limit_bytes(void) {  /* 64 MB; a device with less than 6 GB of memory: 32; less than 3 GB: 16 */
    static atomic_size_t v;
    size_t r = atomic_load(&v);
    if (r) return r;
    unsigned long long ram = 0;
#ifdef _WIN32
    MEMORYSTATUSEX m = {sizeof m};
    if (GlobalMemoryStatusEx(&m)) ram = m.ullTotalPhys;
#else
    const long n = sysconf(_SC_PHYS_PAGES), z = sysconf(_SC_PAGESIZE);
    if (n > 0 && z > 0) ram = (unsigned long long)n * (unsigned long long)z;
#endif
    r = ram >= 5ull << 30 ? 64 : ram >= 5ull << 29 ? 32 : 16;  /* (a "6 GB" device reports a little less) */
    const char *e = test_getenv("FFD_TEST_ARTKEEP_MB");  /* TEST: another limit */
    if (e && atoi(e) > 0) r = (size_t)atoi(e);
    atomic_store(&v, r <<= 20);
    return r;
}
static int is_off(void) {  /* TEST: unpacked anew each time, as before */
    static atomic_int v;  /* 0 = not asked yet, 1 = on, 2 = off */
    int r = atomic_load(&v);
    if (!r) atomic_store(&v, r = test_getenv("FFD_TEST_NO_ARTKEEP") ? 2 : 1);
    return r == 2;
}
size_t artkeep_limit(void) { return is_off() ? 0 : limit_bytes(); }
static int is_loud(void) {
    static atomic_int v;
    int r = atomic_load(&v);
    if (!r) atomic_store(&v, r = test_getenv("FFD_ARTKEEP_LOG") ? 2 : 1);
    return r == 2;
}

static uint64_t hash_of(const uint8_t *d, size_t n) {  /* only to find it fast: the path or the bytes decide */
    uint64_t h = n * 0x9E3779B97F4A7C15ull, x;
    for (; n >= 8; d += 8, n -= 8) { memcpy(&x, d, 8); h = (h ^ x) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; }
    for (; n; d++, n--) h = (h ^ *d) * 0x100000001B3ull;
    return h ^ h >> 32;
}
int artkeep_key_file(artkeep_key *k, const char *path) {
    memset(k, 0, sizeof *k);
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA a;  /* (the file is not opened for this: opening takes 0.3 ms with an antivirus program) */
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &a) || a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return 0;
    k->size = (uint64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow;
    k->time = (uint64_t)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
#else
    struct stat st;
    if (stat(path, &st) != 0 || S_ISDIR(st.st_mode)) return 0;
    k->size = (uint64_t)st.st_size;
#ifdef __APPLE__
    k->time = (uint64_t)st.st_mtimespec.tv_sec * 1000000000u + (uint64_t)st.st_mtimespec.tv_nsec;
#else
    k->time = (uint64_t)st.st_mtim.tv_sec * 1000000000u + (uint64_t)st.st_mtim.tv_nsec;
#endif
#endif
    k->path = path;
    k->hash = hash_of((const uint8_t *)path, strlen(path));
    return 1;
}
void artkeep_key_bytes(artkeep_key *k, const uint8_t *bytes, size_t n) {
    memset(k, 0, sizeof *k);
    k->bytes = bytes;
    k->size = n;
    k->hash = is_off() ? 0 : hash_of(bytes, n);
}
static int is_it(const pic_t *p, const artkeep_key *k) {
    if (p->hash != k->hash || p->size != k->size || p->time != k->time || !p->path != !k->path) return 0;
    return k->path ? !strcmp(p->path, k->path) : !memcmp(p->bytes, k->bytes, (size_t)k->size);
}

static void pic_free(pic_t *p) { free(p->path); free(p->bytes); stbi_image_free(p->px); free(p); }
static void all_free(pic_t *p) { while (p) { pic_t *n = p->next; pic_free(p); p = n; } }
/* (these four with the lock held) */
static pic_t *find(const artkeep_key *k) { pic_t *p = g_first; while (p && !is_it(p, k)) p = p->next; return p; }
static void link_first(pic_t *p) { p->prev = NULL; p->next = g_first; if (g_first) g_first->prev = p; else g_last = p; g_first = p; }
static void unlink_pic(pic_t *p) { if (p->prev) p->prev->next = p->next; else g_first = p->next; if (p->next) p->next->prev = p->prev; else g_last = p->prev; p->prev = p->next = NULL; }
static pic_t *drop_over(size_t most) {  /* takes the oldest out until `most` bytes are left; -> those to be freed. One that is handed out goes when it is given back */
    pic_t *out = NULL;
    while (g_last && g_room > most) {
        pic_t *p = g_last;
        unlink_pic(p); p->kept = 0; g_room -= p->room;
        if (!p->refs) { p->next = out; out = p; }
    }
    return out;
}

const uint8_t *artkeep_take(const artkeep_key *k, int *w, int *h, void **ref) {
    *ref = NULL;
    if (is_off()) return NULL;
    lock();
    pic_t *p = find(k);
    if (p) { unlink_pic(p); link_first(p); p->refs++; }
    unlock();
    if (!p) return NULL;
    *w = p->w; *h = p->h; *ref = p;
    if (is_loud()) rt_log("artkeep: %dx%d from memory\n", p->w, p->h);
    return p->px;
}
void artkeep_give_back(void *ref) {
    pic_t *p = ref;
    if (!p) return;
    lock();
    const int gone = --p->refs == 0 && !p->kept;
    unlock();
    if (gone) pic_free(p);
}
unsigned artkeep_round(void) { lock(); const unsigned r = g_round; unlock(); return r; }
/* -> the picture handed out (refs 1), or NULL when it was not asked for or there is no memory (then px stays the caller's: *mine = 0) */
static pic_t *put_in(const artkeep_key *k, int w, int h, uint8_t *px, unsigned round, int hand_out, int *mine) {
    const size_t kl = k->path ? strlen(k->path) + 1 : (size_t)k->size, room = (size_t)w * (size_t)h * 4 + kl + sizeof(pic_t), most = limit_bytes();
    const int keep = !is_off() && room <= most / 2;
    pic_t *p = calloc(1, sizeof *p);
    uint8_t *kb = keep ? malloc(kl ? kl : 1) : NULL;
    *mine = p != NULL;
    if (!p) { free(kb); return NULL; }
    if (kb) memcpy(kb, k->path ? (const uint8_t *)k->path : k->bytes, kl);
    if (k->path) p->path = (char *)kb; else p->bytes = kb;
    p->px = px; p->w = w; p->h = h; p->size = k->size; p->time = k->time; p->hash = k->hash; p->room = room; p->refs = hand_out;
    pic_t *old = NULL;
    lock();
    if (kb && round == g_round && !find(k)) { old = drop_over(most - room); link_first(p); p->kept = 1; g_room += room; }
    const int kept = p->kept;
    const size_t now = g_room;
    unlock();
    all_free(old);
    if (kept && is_loud()) rt_log("artkeep: %dx%d unpacked and kept, %.1f MB in all\n", w, h, (double)now / 1048576);
    if (!kept && !hand_out) { pic_free(p); p = NULL; }
    return hand_out ? p : NULL;
}
void artkeep_put(const artkeep_key *k, int w, int h, uint8_t *px, unsigned round) {
    int mine;
    put_in(k, w, h, px, round, 0, &mine);
    if (!mine) stbi_image_free(px);
}
void artkeep_forget(void) {
    lock();
    g_round++;
    pic_t *old = drop_over(0);
    unlock();
    all_free(old);
}
const uint8_t *artkeep_png(const artkeep_key *k, const uint8_t *file, size_t len, int *w, int *h, void **ref) {
    const uint8_t *px = artkeep_take(k, w, h, ref);
    if (px) return px;
    const unsigned round = artkeep_round();
    int n = 0, mine;
    uint8_t *made = stbi_load_from_memory(file, (int)len, w, h, &n, 4);
    if (!made) return NULL;
    pic_t *p = put_in(k, *w, *h, made, round, 1, &mine);
    if (!mine) { stbi_image_free(made); return NULL; }
    *ref = p;
    return p->px;
}
