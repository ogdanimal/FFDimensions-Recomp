#!/usr/bin/env bash
# firstrun.c's present(): a new version is said to live only after a page is really on the screen (the update's guard waits for that word). Takes the function out of the
# source and runs it with stand-ins: firstrun-present-test.sh WORKFOLDER
set -euo pipefail
R=$(cd "$(dirname "$0")/../.." && pwd); S=${SRC:-$R/src}; W=${1:?firstrun-present-test.sh WORKFOLDER}; mkdir -p "$W"
{ cat <<'H'
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
typedef struct { int w; } SDL_Surface;
#define SDL_PIXELFORMAT_RGBA32 0
#define SDL_BLENDMODE_NONE 0
static struct { int w, h; unsigned char *px; } g_cv;
static void *g_w;
static char did[100];
static int no_surface, no_show;
static SDL_Surface g_s;
static void say(const char *t) { strcat(did, t); }
static SDL_Surface *SDL_GetWindowSurface(void *w) { (void)w; return no_surface ? NULL : &g_s; }
static SDL_Surface *SDL_CreateSurfaceFrom(int w, int h, int f, void *p, int n) { (void)w; (void)h; (void)f; (void)p; (void)n; return &g_s; }
static bool SDL_SetSurfaceBlendMode(SDL_Surface *s, int m) { (void)s; (void)m; return true; }
static bool SDL_BlitSurface(SDL_Surface *a, void *b, SDL_Surface *c, void *d) { (void)a; (void)b; (void)c; (void)d; say("draw "); return true; }
static void SDL_DestroySurface(SDL_Surface *s) { (void)s; }
static bool SDL_UpdateWindowSurface(void *w) { (void)w; if (no_show) return false; say("shown "); return true; }
static void update_alive(void) { say("lives "); }
H
  sed -n '/^static void present(void) {/,/^}/p' "$S/host/firstrun.c"
  cat <<'H'
static int bad;
static void is(const char *want, const char *what) { did[0] = 0; present(); if (strcmp(did, want)) { bad = 1; printf("FAILED %s: \"%s\", expected \"%s\"\n", what, did, want); } }
int main(void) {
    is("draw shown lives ", "a page is shown"); no_show = 1; is("draw ", "the window doesn't take it"); no_surface = 1; is("", "no surface at all");
    if (!bad) puts("3 cases right");
    return bad;
}
H
} > "$W/present.c"
"${CC:-cc}" -std=gnu11 -O1 -Wall -o "$W/present" "$W/present.c"
"$W/present"
