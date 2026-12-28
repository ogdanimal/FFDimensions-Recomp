/* see artsets.h */
#include "artsets.h"
#include "custom_assets.h"
#include "datadir.h"
#include "../runtime/runtime.h"
#include "../runtime/win32.h"  /* Windows: setenv (nothing elsewhere) */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int artset_id_ok(const char *s) {
    static const char *const dev[] = {"con", "prn", "aux", "nul"};  /* folder names Windows keeps for devices (security review B8) */
    size_t n = strlen(s);
    if (!n || n >= PXSET_ID || *s == '-') return 0;
    for (int i = 0; i < 4; i++) if (!strcmp(s, dev[i])) return 0;
    if (n == 4 && (!strncmp(s, "com", 3) || !strncmp(s, "lpt", 3)) && s[3] >= '0' && s[3] <= '9') return 0;
    for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '-')) return 0;
    return 1;
}
/* a line's value as text for the screen: no control characters, cut at a whole character */
static void put_text(char *out, size_t n, const char *v) {
    size_t o = 0;
    while (*v && o + 1 < n) { if ((unsigned char)*v >= 0x20 && *v != 0x7f) out[o++] = *v; v++; }
    if (*v) { while (o > 0 && ((unsigned char)out[o - 1] & 0xC0) == 0x80) o--; if (o > 0 && (unsigned char)out[o - 1] >= 0xC0) o--; }
    out[o] = 0;
}
int artset_read(const char *file, artset_t *s) {
    memset(s, 0, sizeof *s);
    s->order = 100;
    size_t len = 0;
    char *t = SDL_LoadFile(file, &len);
    if (!t) return -1;
    if (len > 65536) { SDL_free(t); return -1; }
    for (char *l = t, *nx; l && *l; l = nx) {
        nx = strpbrk(l, "\r\n");
        if (nx) *nx++ = 0;
        if (!strncmp(l, "\xef\xbb\xbf", 3)) l += 3;
        char *v = strchr(l, '=');
        if (!v) continue;
        *v++ = 0;
        if (!strcmp(l, "id")) { if (artset_id_ok(v)) snprintf(s->id, sizeof s->id, "%s", v); }
        else if (!strcmp(l, "name")) put_text(s->name, sizeof s->name, v);
        else if (!strcmp(l, "maker")) put_text(s->maker, sizeof s->maker, v);
        else if (!strcmp(l, "order")) s->order = atoi(v);
        else if (!strcmp(l, "hidden")) s->hidden = atoi(v) != 0;
    }
    SDL_free(t);
    if (s->id[0] && !s->name[0]) snprintf(s->name, sizeof s->name, "%s", s->id);
    return s->id[0] ? 0 : -1;
}

static artset_t g_sets[ARTSETS_MAX];
static int g_n, g_gen = -1, g_mixed;
static int exists(const char *p) { return SDL_GetPathInfo(p, NULL); }
const char *artset_dir(const char *id, char *out, size_t n) {
    if (!strcmp(id, PXSET_FIRST)) snprintf(out, n, "%s", custom_dir());
    else snprintf(out, n, "%s/custom.sets/%s", datadir_root(), id);
    return out;
}
static int by_order(const void *a, const void *b) {
    const artset_t *x = a, *y = b;
    return x->order != y->order ? (x->order < y->order ? -1 : 1) : strcmp(x->id, y->id);
}
static SDL_EnumerationResult SDLCALL set_cb(void *u, const char *dir, const char *name) {
    (void)u; (void)dir;
    char d[1300], p[1400];
    if (!artset_id_ok(name) || !strcmp(name, PXSET_FIRST) || !strcmp(name, PXSET_MIXED) || !strcmp(name, PXSET_IMODE) || g_n >= ARTSETS_MAX) return SDL_ENUM_CONTINUE;
    artset_dir(name, d, sizeof d);
    snprintf(p, sizeof p, "%s/import.txt", d);  /* written last by the import: the set is whole */
    if (!exists(p)) return SDL_ENUM_CONTINUE;
    snprintf(p, sizeof p, "%s/Set.txt", d);
    artset_t *s = &g_sets[g_n];
    if (!strcmp(name, PXSET_OWN)) { memset(s, 0, sizeof *s); snprintf(s->id, sizeof s->id, "%s", name); snprintf(s->name, sizeof s->name, "Your pixel art"); s->order = 1000; }  /* the player's own pictures: after the packs */
    else if (artset_read(p, s) || strcmp(s->id, name)) { memset(s, 0, sizeof *s); snprintf(s->id, sizeof s->id, "%s", name); snprintf(s->name, sizeof s->name, "%s", name); s->order = 100; }
    g_n++;
    return SDL_ENUM_CONTINUE;
}
/* Rows.txt, see artsets.h. Anything that cannot be read makes the lists longer, never shorter: a line that is no "<row>=<ids>", a file that is too
 * large or without a usable "sets=" = as if there were no file; an id that breaks the rule, a row named twice = that row lists all sets */
#define ROWS_MAX 16
#define ROWS_SIZE 4096
static struct { char name[16], ids[ARTSETS_MAX][PXSET_ID]; int n; } g_row[ROWS_MAX];  /* [0] = "sets"; n -1 = not usable */
static int g_nrow;
static int rows_line(char *l) {  /* 0 = read */
    while (*l == ' ' || *l == '\t') l++;
    size_t len = strlen(l);
    while (len && (l[len - 1] == ' ' || l[len - 1] == '\t')) l[--len] = 0;
    if (!len || *l == '#') return 0;
    char *v = strchr(l, '=');
    if (!v || v == l || v - l >= (int)sizeof g_row[0].name) return -1;
    *v++ = 0;
    int r = 0;
    while (r < g_nrow && strcmp(g_row[r].name, l)) r++;
    if (r < g_nrow && g_row[r].n) { g_row[r].n = -1; return 0; }  /* (a second line; [0] is there from the start, empty) */
    if (r == g_nrow) { if (r == ROWS_MAX) return -1; g_nrow++; snprintf(g_row[r].name, sizeof g_row[r].name, "%s", l); }
    g_row[r].n = 0;
    for (char *id = v, *nx; id && *v; id = nx) {
        nx = strchr(id, ',');
        if (nx) *nx++ = 0;
        if (!artset_id_ok(id) || g_row[r].n == ARTSETS_MAX) { g_row[r].n = -1; return 0; }
        snprintf(g_row[r].ids[g_row[r].n++], PXSET_ID, "%s", id);
    }
    return 0;
}
static void rows_read(void) {
    char p[1400];
    SDL_PathInfo pi;
    size_t len = 0;
    memset(g_row, 0, sizeof g_row);
    g_nrow = 0;
    snprintf(p, sizeof p, "%s/custom.sets/" PXSET_MIXED "/Rows.txt", datadir_root());
    if (!SDL_GetPathInfo(p, &pi) || pi.type != SDL_PATHTYPE_FILE) return;
    char *t = pi.size <= ROWS_SIZE ? SDL_LoadFile(p, &len) : NULL;
    int bad = !t || strlen(t) != len;
    snprintf(g_row[0].name, sizeof g_row[0].name, "sets");
    g_nrow = 1;
    for (char *l = t, *nx; !bad && l && *l; l = nx) {
        nx = strpbrk(l, "\r\n");
        if (nx) *nx++ = 0;
        if (!strncmp(l, "\xef\xbb\xbf", 3)) l += 3;
        bad = rows_line(l) != 0;
    }
    SDL_free(t);
    if (bad || g_row[0].n < 1) { g_nrow = 0; rt_log("custom: Rows.txt cannot be read: every row lists all sets\n"); }
}
static int has(const char *id) { for (int i = 0; i < g_n; i++) if (!strcmp(g_sets[i].id, id)) return 1; return 0; }
static void scan(void) {
    if (g_gen == custom_art_gen() || !datadir_root()[0]) return;
    g_gen = custom_art_gen();
    g_n = g_mixed = 0;
    rows_read();
    char p[1400];
    if (custom_ready()) {
        artset_t *s = &g_sets[g_n++];
        snprintf(p, sizeof p, "%s/Set.txt", custom_dir());
        if (artset_read(p, s)) { memset(s, 0, sizeof *s); snprintf(s->name, sizeof s->name, "Your pixel art"); s->order = 1; }  /* an import before v0.8.0, or loose pictures */
        snprintf(s->id, sizeof s->id, "%s", PXSET_FIRST);
        s->hidden = 0;
    }
    snprintf(p, sizeof p, "%s/custom.sets", datadir_root());
    if (exists(p)) SDL_EnumerateDirectory(p, set_cb, NULL);
    if (has(PXSET_OWN) && !strcmp(g_sets[0].id, PXSET_FIRST) && !strcmp(g_sets[0].name, "Your pixel art"))  /* an older version ran in between: the next import puts them together */
        snprintf(g_sets[0].name, sizeof g_sets[0].name, "Older pixel art");
    qsort(g_sets, (size_t)g_n, sizeof *g_sets, by_order);
    snprintf(p, sizeof p, "%s/custom.sets/" PXSET_MIXED "/Mixed.txt", datadir_root());
    size_t len = 0;
    char *t = g_n > 1 ? SDL_LoadFile(p, &len) : NULL, def[PXSET_ID] = PXSET_FIRST;
    if (t) {
        for (char *l = t; l && *l; l = strchr(l, '\n'), l = l ? l + 1 : NULL) if (sscanf(l, " default = %23[a-z0-9-]", def) == 1) break;
        g_mixed = has(def);
        /* the FFLegends pack beside its Mixed: only a source of it (owner 12-24). Whoever chose it before sees Mixed */
        for (int i = 0; g_mixed && i < g_n; i++) if (!strcmp(g_sets[i].id, PXSET_FIRST) && !strcmp(g_sets[i].name, ARTSET_FFL)) g_sets[i].hidden = 1;
        SDL_free(t);
    }
}
int artsets(const artset_t **list) { scan(); if (list) *list = g_sets; return g_n; }
static int shown(void) { int n = 0; scan(); for (int i = 0; i < g_n; i++) n += !g_sets[i].hidden; return n; }
int artsets_choice(void) { return shown() + g_mixed > 1; }
int artsets_several(void) { return shown() > 1; }
int artset_mixed(void) { scan(); return g_mixed; }
int artset_mix_uses(const char *id) {  /* Mixed.txt as pixpack.c reads it: "default=<id>" (none: the first set), then "<picture>=<id>" */
    char p[1400];
    snprintf(p, sizeof p, "%s/custom.sets/" PXSET_MIXED "/Mixed.txt", datadir_root());
    char *t = SDL_LoadFile(p, NULL);
    if (!t) return 0;
    int uses = 0, def = 0;
    for (char *l = t; l && *l && !uses; l = strchr(l, '\n'), l = l ? l + 1 : NULL) {
        char nm[40], set[PXSET_ID];
        if (sscanf(l, " %39[a-z0-9_] = %23[a-z0-9-]", nm, set) != 2 || !strcmp(nm, "id") || !strcmp(nm, "name")) continue;
        def |= !strcmp(nm, "default");
        uses = !strcmp(set, id);
    }
    SDL_free(t);
    return uses || (!def && !strcmp(id, PXSET_FIRST));
}
int artset_row(const char *row, const char *ids[ARTSETS_MAX]) {
    scan();
    for (int r = 1; r < g_nrow; r++) if (!strcmp(g_row[r].name, row)) {
        for (int i = 0; i < g_row[r].n; i++) ids[i] = g_row[r].ids[i];
        return g_row[r].n;
    }
    return -1;
}
int artset_spoken(const char *id) {
    scan();
    for (int i = 0; g_nrow && i < g_row[0].n; i++) if (!strcmp(g_row[0].ids[i], id)) return 1;
    return 0;
}
const char *artset_say(const char *name) { return !strcmp(name, ARTSET_FFL) ? "ogdanimal" : name; }
const char *artset_name(const char *id) {
    scan();
    if (!strcmp(id, PXSET_MIXED)) return "Pixel Mix";
    if (!strcmp(id, PXSET_IMODE)) return "i-mode";
    for (int i = 0; i < g_n; i++) if (!strcmp(g_sets[i].id, id)) return artset_say(g_sets[i].name);
    return "";
}
static const char *def_set(void) {  /* "Pixel art" with no set chosen */
    if (g_mixed) return PXSET_MIXED;
    if (has(PXSET_FIRST)) return PXSET_FIRST;
    for (int i = 0; i < g_n; i++) if (!g_sets[i].hidden) return g_sets[i].id;  /* (the own set comes last) */
    return PXSET_FIRST;  /* no art set: the conversion */
}
void artsets_env(void) {
    char p[1300], l[ARTSETS_MAX * PXSET_ID + 32] = ",";
    int more = 0;
    scan();
    for (int i = 0; i < g_n; i++) {
        more |= strcmp(g_sets[i].id, PXSET_FIRST) != 0;
        if (!g_sets[i].hidden) snprintf(l + strlen(l), sizeof l - strlen(l), "%s,", g_sets[i].id);
    }
    if (g_mixed) snprintf(l + strlen(l), sizeof l - strlen(l), PXSET_MIXED ",");
    snprintf(p, sizeof p, "%s/custom.sets", datadir_root());
    if (more) setenv("FFD_SETS_DIR", p, 1); else unsetenv("FFD_SETS_DIR");
    setenv("FFD_SETS", l, 1);
    setenv("FFD_SETS_DEFAULT", def_set(), 1);
}
