/* Checked writes and the folder swap of the art imports, see artstore.h */
#include "artstore.h"
#include "../runtime/runtime.h"    /* rt_log */
#include "../runtime/testhooks.h"
#include "../third_party/stb/stb_image_write.h"  /* declarations: the implementation is in gl1.cpp */
#include <stdio.h>
#include <stdlib.h>

static int g_bad;         /* imports run one at a time, each on one thread */
static int64_t g_room = -1;  /* FFD_TEST_ART_DISK_KB=N: the disk is full after N KB (tests); -1 = the real disk only */

static void bad(const char *what, const char *path) {
    if (!g_bad) rt_log("art import: %s %s: %s\n", what, path, SDL_GetError());
    g_bad = 1;
}
void as_begin(void) {
    const char *e = test_getenv("FFD_TEST_ART_DISK_KB");
    g_bad = 0;
    g_room = e ? atoll(e) * 1024 : -1;
}
int as_failed(void) { return g_bad; }
void as_fail(const char *what, const char *path) { bad(what, path); }
SDL_IOStream *as_open(const char *path) {
    SDL_IOStream *io = SDL_IOFromFile(path, "wb");
    if (!io) bad("cannot create", path);
    return io;
}
int as_write(SDL_IOStream *io, const void *d, size_t n) {
    int ok = 1;
    if (g_room >= 0 && (g_room -= (int64_t)n) < 0) { g_room = 0; ok = SDL_SetError("FFD_TEST_ART_DISK_KB"); }
    if (!ok || SDL_WriteIO(io, d, n) != n) { bad("write failed", ""); return -1; }
    return 0;
}
int as_close(SDL_IOStream *io) {
    if (!SDL_CloseIO(io)) { bad("close failed", ""); return -1; }  /* stdio: what was still buffered did not fit */
    return 0;
}
int as_save(const char *path, const void *d, size_t n) {
    SDL_IOStream *io = as_open(path);
    if (!io) return -1;
    int r = as_write(io, d, n);
    return as_close(io) || r ? -1 : 0;
}
typedef struct { SDL_IOStream *io; long n; int bad; } png_t;
static void png_cb(void *ctx, void *data, int size) {
    png_t *p = ctx;
    if (p->bad || as_write(p->io, data, (size_t)size)) p->bad = 1;
    else p->n += size;
}
long as_png(const char *path, int w, int h, const uint8_t *rgba) {
    png_t p = {as_open(path), 0, 0};
    if (!p.io) return -1;
    int ok = stbi_write_png_to_func(png_cb, &p, w, h, 4, rgba, w * 4);
    if (!ok) bad("out of memory for", path);
    return as_close(p.io) || !ok || p.bad ? -1 : p.n;
}

/* ---- the swap ---- */
static int exists(const char *p) { return SDL_GetPathInfo(p, NULL); }
/* Windows refuses to rename a folder while a file in it is open (a virus scanner, an Explorer preview): half a second of tries */
int as_move(const char *from, const char *to) {
    for (int i = 0; i < 10; i++) {
        if (i) SDL_Delay(50);
        if (SDL_RenamePath(from, to)) return 0;
    }
    rt_log("art import: cannot move %s to %s: %s\n", from, to, SDL_GetError());
    return -1;
}
void as_recover(const char *set, as_rm_t rm) {
    char old[1400];
    snprintf(old, sizeof old, "%s.old", set);
    if (!exists(old)) return;
    if (!exists(set)) {
        if (as_move(old, set) == 0) rt_log("art import: %s was left moved aside by an interrupted import: put back\n", set);
        return;  /* (not moved: kept, tried again at the next start) */
    }
    rm(old);
}
static SDL_EnumerationResult SDLCALL newest_cb(void *u, const char *dir, const char *name) {
    char p[1700];
    SDL_PathInfo pi;
    snprintf(p, sizeof p, "%s%s", dir, name);
    if (SDL_GetPathInfo(p, &pi) && pi.modify_time > *(SDL_Time *)u) *(SDL_Time *)u = pi.modify_time;
    return SDL_ENUM_CONTINUE;
}
void as_tidy(const char *set, as_rm_t rm) {
    char old[1400], neu[1400];
    SDL_PathInfo pi;
    SDL_Time now = 0;
    snprintf(old, sizeof old, "%s.old", set);
    snprintf(neu, sizeof neu, "%s.new", set);
    if (!exists(set) || exists(old) || !SDL_GetPathInfo(neu, &pi) || !SDL_GetCurrentTime(&now)) return;
    SDL_Time last = pi.modify_time;  /* the folder's own time and its entries' (a file made one level down changes that folder's) */
    if (pi.type == SDL_PATHTYPE_DIRECTORY) SDL_EnumerateDirectory(neu, newest_cb, &last);
    if (last > now || now - last < SDL_SECONDS_TO_NS(600)) return;
    rm(neu);
    rt_log("art import: %s, left by an import that did not end, %s\n", neu, exists(neu) ? "could not be removed" : "removed");
}
int as_swap(const char *set, as_rm_t rm) {
    char old[1400], neu[1400];
    snprintf(old, sizeof old, "%s.old", set);
    snprintf(neu, sizeof neu, "%s.new", set);
    const char *t = test_getenv("FFD_TEST_ART_SWAP");  /* tests: "in" = the second rename fails, "exit" = the process ends between the two */
    as_recover(set, rm);
    if (exists(old)) { rt_log("art import: %s cannot be removed\n", old); return -1; }
    int had = exists(set);
    if (had && as_move(set, old)) return -1;
    if (t && !SDL_strcmp(t, "exit")) _Exit(9);
    if ((t && !SDL_strcmp(t, "in")) || as_move(neu, set)) {
        if (had) as_move(old, set);  /* (this one failing too: as_recover at the next start) */
        return -1;
    }
    if (had) rm(old);
    return 0;
}
