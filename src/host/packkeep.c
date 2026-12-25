/* see packkeep.h */
#include "packkeep.h"
#include "artstore.h"
#include "custom_assets.h"
#include "datadir.h"
#include "pix2010.h"
#include "../runtime/runtime.h"
#include "../runtime/sha256.h"
#include "../runtime/testhooks.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SDL_AtomicInt g_lock;
void pk_lock(void) { while (!SDL_CompareAndSwapAtomicInt(&g_lock, 0, 1)) SDL_Delay(20); }
void pk_unlock(void) { SDL_SetAtomicInt(&g_lock, 0); }

/* <data>/pack holds three files of ours; nothing is written, read or deleted through a link */
static SDL_AtomicInt g_gen;  /* +1 when the kept zip changed */
static const char *path(char *o, size_t n, const char *name) { snprintf(o, n, "%s/pack%s%s", datadir_root(), name[0] ? "/" : "", name); return o; }
static int pack_dir(int make) {
    char d[1300];
    SDL_PathInfo pi;
    if (!datadir_root()[0]) return -1;
    path(d, sizeof d, "");
    if (datadir_is_link(d)) return -1;
    if (SDL_GetPathInfo(d, &pi)) return pi.type == SDL_PATHTYPE_DIRECTORY ? 0 : -1;
    return make && SDL_CreateDirectory(d) ? 0 : -1;
}
static void drop(const char *name) { char p[1300]; if (!pack_dir(0)) SDL_RemovePath(path(p, sizeof p, name)); }
static int save(const char *name, const void *d, size_t n) {  /* a new file, then put in place */
    char p[1300], t[1310];
    if (pack_dir(1)) return -1;
    path(p, sizeof p, name);
    snprintf(t, sizeof t, "%s.new", p);
    SDL_RemovePath(t);
    SDL_IOStream *io = SDL_IOFromFile(t, "wb");
    int ok = io && SDL_WriteIO(io, d, n) == n;
    if (io && !SDL_CloseIO(io)) ok = 0;
    if (ok && SDL_RenamePath(t, p)) return 0;
    SDL_RemovePath(t);
    return -1;
}
static void sha_of(const void *d, size_t n, char hex[65]) { sha256_t s; sha256_init(&s); sha256_update(&s, d, n); sha256_hex(&s, hex); }
static int noted(long long *size, char hex[65]) {  /* pack.txt: what pack.zip is; without it there is no kept zip */
    char p[1300];
    if (pack_dir(0)) return -1;
    char *t = SDL_LoadFile(path(p, sizeof p, "pack.txt"), NULL);
    int ok = t && sscanf(t, "size=%lld sha256=%64[0-9a-f]", size, hex) == 2 && strlen(hex) == 64 && *size > 0 && *size <= PK_MAX;
    SDL_free(t);
    return ok ? 0 : -1;
}
int pk_kept(char sha256[65]) { long long n; return !noted(&n, sha256); }
int pk_keep_zip(const void *zip, size_t len) {
    char t[160], hex[65];
    if (!len || (long long)len > PK_MAX) return -1;
    drop("pack.txt"); drop("tried.txt");  /* the note last: a kept zip without one is not used */
    sha_of(zip, len, hex);
    int n = snprintf(t, sizeof t, "size=%lld\nsha256=%s\n", (long long)len, hex);
    int bad = save("pack.zip", zip, len) || save("pack.txt", t, (size_t)n);
    if (bad) drop("pack.zip");
    SDL_AddAtomicInt(&g_gen, 1);
    rt_log("pixel art: %s for later versions (%lld bytes)\n", bad ? "could not be kept" : "kept", (long long)len);
    return bad ? -1 : 0;
}
/* a zip of our own, nothing compressed: <number>/<chapter folder>/sp/<file> and .../bin/<file>, as the converter looks for them */
typedef struct { uint8_t *z, *cd; size_t n, cap, cn, ccap; int files, bad; char pre[200]; } zip_t;
static void put(uint8_t **b, size_t *n, size_t *cap, const void *d, size_t l, int *bad) {
    if (*bad || (long long)(*n + l) > PK_MAX) { *bad = 1; return; }
    if (*n + l > *cap) { size_t c = (*n + l) * 2; uint8_t *q = realloc(*b, c); if (!q) { *bad = 1; return; } *b = q; *cap = c; }
    memcpy(*b + *n, d, l);
    *n += l;
}
static void le(uint8_t *p, uint32_t v, int n) { for (int i = 0; i < n; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static void zip_add(zip_t *z, const char *file, const char *name) {
    char nm[600];
    size_t len = 0;
    int nl = snprintf(nm, sizeof nm, "%s/%s", z->pre, name);
    if (nl <= 0 || nl >= (int)sizeof nm) { z->bad = 1; return; }
    uint8_t *d = SDL_LoadFile(file, &len);
    if (!d || (long long)len > PK_MAX) { z->bad = 1; SDL_free(d); return; }
    uint32_t crc = SDL_crc32(0, d, len), off = (uint32_t)z->n;
    uint8_t h[30] = {'P', 'K', 3, 4, 10}, c[46] = {'P', 'K', 1, 2, 10, 0, 10};
    le(h + 14, crc, 4); le(h + 18, (uint32_t)len, 4); le(h + 22, (uint32_t)len, 4); le(h + 26, (uint32_t)nl, 2);
    memcpy(c + 16, h + 14, 14); le(c + 42, off, 4);
    put(&z->z, &z->n, &z->cap, h, 30, &z->bad); put(&z->z, &z->n, &z->cap, nm, (size_t)nl, &z->bad); put(&z->z, &z->n, &z->cap, d, len, &z->bad);
    put(&z->cd, &z->cn, &z->ccap, c, 46, &z->bad); put(&z->cd, &z->cn, &z->ccap, nm, (size_t)nl, &z->bad);
    z->files++;
    SDL_free(d);
}
static const char *slash(const char *p) { const char *s = strrchr(p, '/'), *b = strrchr(p, '\\'); return b > s ? b : s; }
static SDL_EnumerationResult SDLCALL bin_cb(void *u, const char *dir, const char *name) {
    size_t l = strlen(name);
    if (l > 4 && (!SDL_strcasecmp(name + l - 4, ".jar") || !SDL_strcasecmp(name + l - 4, ".jam"))) {
        char p[1500], n[400];
        snprintf(p, sizeof p, "%s%s", dir, name);
        snprintf(n, sizeof n, "bin/%s", name);
        zip_add(u, p, n);
    }
    return SDL_ENUM_CONTINUE;
}
int pk_keep_folder(void) {
    zip_t z = {0};
    const char *sp;
    for (int i = 0; (sp = pix2010_source(i)); i++) {  /* <chapter>/<any>/<name>.sp, and <chapter>/bin next to it */
        char ch[1200], n[400], bin[1300];
        const char *f = slash(sp);
        if (!f) { z.bad = 1; break; }
        snprintf(ch, sizeof ch, "%.*s", (int)(f - sp), sp);
        char *s = (char *)slash(ch);
        if (s) *s = 0;
        const char *label = slash(ch) ? slash(ch) + 1 : ch;
        snprintf(z.pre, sizeof z.pre, "%02d/%s", i, label);
        snprintf(n, sizeof n, "sp/%s", f + 1);
        zip_add(&z, sp, n);
        snprintf(bin, sizeof bin, "%s/bin", ch);
        SDL_EnumerateDirectory(bin, bin_cb, &z);
    }
    uint8_t e[22] = {'P', 'K', 5, 6};
    le(e + 8, (uint32_t)z.files, 2); le(e + 10, (uint32_t)z.files, 2); le(e + 12, (uint32_t)z.cn, 4); le(e + 16, (uint32_t)z.n, 4);
    if (z.files) { put(&z.z, &z.n, &z.cap, z.cd ? z.cd : e, z.cn, &z.bad); put(&z.z, &z.n, &z.cap, e, 22, &z.bad); }
    int r = z.files && !z.bad ? pk_keep_zip(z.z, z.n) : -1;
    if (r && (z.bad || !z.files)) rt_log("pixel art: the folder's downloads could not be kept\n");
    free(z.z); free(z.cd);
    return r;
}
long long pk_size(void) {
    static int gen = -1;
    static long long size;
    int g = SDL_GetAtomicInt(&g_gen);
    if (g != gen) {
        char p[1300], hex[65];
        SDL_PathInfo pi;
        gen = g; size = 0;
        long long n;
        if (!noted(&n, hex) && SDL_GetPathInfo(path(p, sizeof p, "pack.zip"), &pi) && (long long)pi.size == n) size = n;
    }
    return size;
}
int pk_remove(void) {
    char d[1300];
    SDL_PathInfo pi;
    drop("pack.txt"); drop("tried.txt"); drop("pack.zip"); drop("pack.zip.new"); drop("pack.txt.new"); drop("tried.txt.new");
    int left = !pack_dir(0) && SDL_GetPathInfo(path(d, sizeof d, "pack.zip"), &pi);
    if (!pack_dir(0)) SDL_RemovePath(path(d, sizeof d, ""));  /* when it is empty */
    SDL_AddAtomicInt(&g_gen, 1);
    return left ? -1 : 0;
}

/* ---- the rebuild ---- */
static SDL_Thread *g_th;
static SDL_AtomicInt g_state;  /* 1 running, 2 done, 3 failed */
static int g_failed, g_what;  /* g_what: 1 the conversion, 0 only the art sets' recoloured copies */
static void tried(int n) { char t[40]; save("tried.txt", t, (size_t)snprintf(t, sizeof t, "%d %d\n", PIX2010_CONVERTER, n)); }
static int tried_n(void) {
    char p[1300];
    int conv = 0, n = 0;
    char *t = pack_dir(0) ? NULL : SDL_LoadFile(path(p, sizeof p, "tried.txt"), NULL);
    int ok = t && sscanf(t, "%d %d", &conv, &n) == 2 && conv == PIX2010_CONVERTER;
    SDL_free(t);
    return ok ? n : 0;
}
static int rebuild(void) {  /* what is hashed is what is unpacked: one buffer */
    static char msg[8192];
    char p[1300], hex[65], h[65], unz[1300], err[300] = "";
    long long size;
    size_t len = 0;
    if (noted(&size, hex)) return -1;
    uint8_t *z = SDL_LoadFile(path(p, sizeof p, "pack.zip"), &len);
    int ok = z && (long long)len == size;
    if (ok) { sha_of(z, len, h); ok = !strcmp(h, hex); }
    if (!ok) {
        rt_log("pixel art: the kept zip is damaged, removed\n");
        SDL_free(z);
        pk_remove();
        return -1;
    }
    snprintf(unz, sizeof unz, "%s/custom.pixel-unzip", datadir_root());
    custom_rm_tree(unz);
    custom_begin();
    int rc = custom_unzip_mem(z, len, unz, err, sizeof err);
    SDL_free(z);
    if (!rc) rc = pix2010_import(unz, msg, sizeof msg);
    custom_rm_tree(unz);
    rt_log("pixel art: made again from the kept zip: %s %s\n", rc ? "failed:" : "done", rc ? err[0] ? err : msg : "");
    return rc;
}
static int SDLCALL rebuild_main(void *u) {
    (void)u;
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
    pk_lock();
    Uint64 t0 = SDL_GetTicks();
    int rc = g_what ? rebuild() : 0;
    if (rc) { if (!pack_dir(0)) tried(2); }  /* not again with this version: the page asks at the next start */
    custom_recolour(0);
    if (!rc && g_what) {
        custom_groups(0);  /* here, not on the game's thread when it takes the new pictures over (custom_env): nearly 3 s on a phone (M 12-22) */
        drop("tried.txt");
    }
    pk_unlock();
    rt_log("pixel art: rebuild %d, %.1f s\n", rc, (double)(SDL_GetTicks() - t0) / 1000);
    SDL_SetAtomicInt(&g_state, rc ? 3 : 2);
    return 0;
}
static int battery_low(void) {
    int pct = -1;
    SDL_PowerState ps = SDL_GetPowerInfo(NULL, &pct);
    if (test_getenv("FFD_TEST_BATTERY")) { ps = SDL_POWERSTATE_ON_BATTERY; pct = atoi(test_getenv("FFD_TEST_BATTERY")); }  /* TEST */
    if (ps != SDL_POWERSTATE_ON_BATTERY || pct < 0 || pct >= 20) return 0;
    rt_log("pixel art: battery at %d %%, the rebuild waits for a later start\n", pct);
    return 1;
}
static int start(int what) {
    g_what = what;
    SDL_SetAtomicInt(&g_state, 1);
    SDL_PropertiesID tp = SDL_CreateProperties();  /* 8 MB of stack, as the import (artflow.c) */
    SDL_SetPointerProperty(tp, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)rebuild_main);
    SDL_SetStringProperty(tp, SDL_PROP_THREAD_CREATE_NAME_STRING, "pixelart");
    SDL_SetNumberProperty(tp, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, 8 << 20);
    g_th = SDL_CreateThreadWithProperties(tp);
    SDL_DestroyProperties(tp);
    if (!g_th) SDL_SetAtomicInt(&g_state, 0);
    return g_th != NULL;
}
int pk_recolour(void) { return !g_th && datadir_ready(FFD_V120) && custom_recolour(1) && !battery_low() && start(0); }
int pk_recolouring(void) { return g_th && !g_what; }
int pk_rebuild(void) {
    if (g_th || !pk_size() || !datadir_ready(FFD_V120)) return 0;
    if (battery_low()) return -1;
    int n = tried_n();
    if (n >= 2) return 0;
    tried(n + 1);  /* before it starts: a rebuild that ends the game must not do so at every start; twice, as the player may just have quit */
    if (tried_n() != n + 1) return 0;  /* it cannot be noted */
    if (!start(1)) return 0;
    rt_log("pixel art: made again for converter %d from the kept zip (try %d)\n", PIX2010_CONVERTER, n + 1);
    return 1;
}
int pk_running(void) { return g_th != NULL; }
int pk_failed(void) { return g_failed; }
int pk_poll(void) {
    int st = SDL_GetAtomicInt(&g_state);
    if (!g_th || st < 2) return 0;
    SDL_WaitThread(g_th, NULL);
    g_th = NULL;
    g_failed = st == 3;
    return st == 2;
}
