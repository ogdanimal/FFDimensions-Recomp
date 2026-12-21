/* Custom asset import, see custom_assets.h and docs/CUSTOM-ASSETS-PLAN.md (owner 12-18). Platform-neutral SDL3 + libc.
 * A pick is read as a handoff (Inventory.csv: its texture rows; Keep-originals.csv, selection Hold and Review/ keep the game's art) or as
 * plain PNGs named like the game's textures; plus one .ttf / .otf. Every picture is checked against the 1.2.0 texture it replaces (its
 * size from main.obb): the texture's size, half of it (written at 2x nearest) or the picture's own size (pixpack pads it). The result
 * goes to <data dir>/custom.new and replaces <data dir>/custom whole only when the import worked. */
#include "../runtime/win32.h"  /* Windows: setenv (nothing elsewhere) */
#include "custom_assets.h"
#include "datadir.h"
#include "pix2010.h"     /* pix2010_portraits */
#include "../runtime/edgeload.h"  /* ffobb_* */
#include "../runtime/font.h"      /* font_probe */
#include "../runtime/sha256.h"
#include "../runtime/runtime.h"   /* rt_log */
#include "../third_party/stb/stb_image.h"        /* declarations: the implementation is in jni.c */
#include "../third_party/stb/stb_image_write.h"  /* declarations: the implementation is in gl1.cpp */

#include <SDL3/SDL.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char g_dir[1200];
static SDL_AtomicInt g_pct;
int custom_progress(void) { return SDL_GetAtomicInt(&g_pct); }
const char *custom_dir(void) {
    const char *r = datadir_root();
    snprintf(g_dir, sizeof g_dir, "%s/custom", r ? r : ".");
    return g_dir;
}
static int is_file(const char *p) { SDL_PathInfo pi; return SDL_GetPathInfo(p, &pi) && pi.type == SDL_PATHTYPE_FILE; }
static int is_dir(const char *p) { SDL_PathInfo pi; return SDL_GetPathInfo(p, &pi) && pi.type == SDL_PATHTYPE_DIRECTORY; }
int custom_ready(void) { char p[1300]; snprintf(p, sizeof p, "%s/import.txt", custom_dir()); return is_file(p); }

static SDL_EnumerationResult SDLCALL first_cb(void *u, const char *dir, const char *name) {
    char *out = u;
    if (name[0] != '.') { snprintf(out, 1300, "%s%s%s", dir, dir[0] && dir[strlen(dir) - 1] == '/' ? "" : "/", name); return SDL_ENUM_SUCCESS; }
    return SDL_ENUM_CONTINUE;
}
int custom_font_file(char *out, size_t n) {
    char d[1300], f[1300] = "";
    snprintf(d, sizeof d, "%s/fonts", custom_dir());
    if (!is_dir(d)) return 0;
    SDL_EnumerateDirectory(d, first_cb, f);
    if (!f[0] || !is_file(f)) return 0;
    snprintf(out, n, "%s", f);
    return 1;
}
void custom_env(void) {
    char p[1300];
    snprintf(p, sizeof p, "%s/art", custom_dir());
    if (is_dir(p)) setenv("FFD_CUSTOM_DIR", p, 0);
    if (custom_font_file(p, sizeof p)) setenv("FFD_FONT_FILE", p, 0);
}

/* ---- our own folders: removed file by file (only below the data folder's custom*, never anything the player picked) ---- */
static int own_path(const char *p) {
    const char *r = datadir_root();
    size_t L = r ? strlen(r) : 0;
    return L && !strncmp(p, r, L) && (p[L] == '/' || p[L] == '\\') && !strncmp(p + L + 1, "custom", 6);
}
static SDL_EnumerationResult SDLCALL rm_cb(void *u, const char *dir, const char *name) {
    int *depth = u;
    char p[1400];
    snprintf(p, sizeof p, "%s%s%s", dir, dir[0] && dir[strlen(dir) - 1] == '/' ? "" : "/", name);
    if (is_dir(p)) { if (*depth < 16) { (*depth)++; SDL_EnumerateDirectory(p, rm_cb, depth); (*depth)--; } }
    SDL_RemovePath(p);
    return SDL_ENUM_CONTINUE;
}
static int rm_tree(const char *p) {
    if (!own_path(p)) return -1;
    if (!is_dir(p)) { if (is_file(p)) SDL_RemovePath(p); return 0; }
    int depth = 0;
    SDL_EnumerateDirectory(p, rm_cb, &depth);
    return SDL_RemovePath(p) ? 0 : -1;
}
static int g_art_gen;
void custom_art_changed(void) { g_art_gen++; }
int custom_art_gen(void) { return g_art_gen; }
int custom_remove(void) { return rm_tree(custom_dir()) == 0 && !is_dir(custom_dir()) ? 0 : -1; }

static int save_file(const char *p, const void *d, size_t n) {
    SDL_IOStream *io = SDL_IOFromFile(p, "wb");
    if (!io) return -1;
    int ok = SDL_WriteIO(io, d, n) == n;
    return SDL_CloseIO(io) && ok ? 0 : -1;
}
static void mkparents(const char *p) {
    char d[1400];
    snprintf(d, sizeof d, "%s", p);
    char *s = strrchr(d, '/');
    if (s) { *s = 0; SDL_CreateDirectory(d); }
}

/* ---- a .zip: every entry unpacked below <data dir>/custom.unzip (stored / deflate; names with .. or a drive / root refused) ---- */
static uint32_t rd16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t rd32le(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t crc32_of(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1))); }
    return ~c;
}
static int safe_name(const char *n) {
    if (!n[0] || n[0] == '/' || n[0] == '\\' || strchr(n, ':') || strchr(n, '\\')) return 0;
    for (const char *q = n; *q; q++) if ((unsigned char)*q < 0x20) return 0;
    for (const char *q = n; (q = strstr(q, "..")); q += 2) if ((q == n || q[-1] == '/') && (q[2] == '/' || !q[2])) return 0;
    return 1;
}
static int unzip_all(const char *zip, const char *dest, char *err, size_t en) {
    FILE *f = fopen(zip, "rb");
    if (!f) { snprintf(err, en, "The .zip could not be opened."); return -1; }
    int rc = -1;
    uint8_t *tail = NULL, *cd = NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    long tn = size < 65557 ? size : 65557, e = -1;
    if (size < 22 || !(tail = malloc((size_t)tn)) || fseek(f, size - tn, SEEK_SET) || fread(tail, 1, (size_t)tn, f) != (size_t)tn) goto bad;
    for (long i = tn - 22; i >= 0; i--) if (rd32le(tail + i) == 0x06054b50) { e = i; break; }
    if (e < 0) goto bad;
    uint32_t n = rd16(tail + e + 10), cds = rd32le(tail + e + 12), cdo = rd32le(tail + e + 16);
    if (n == 0xFFFF || cdo == 0xFFFFFFFFu || (int64_t)cdo + cds > size || n > 60000 || !(cd = malloc(cds ? cds : 1)) || fseek(f, (long)cdo, SEEK_SET) || fread(cd, 1, cds, f) != cds) goto bad;
    uint64_t total = 0;
    for (uint32_t i = 0, p = 0; i < n; i++) {
        if ((uint64_t)p + 46 > cds || rd32le(cd + p) != 0x02014b50) goto bad;
        uint32_t meth = rd16(cd + p + 10), crc = rd32le(cd + p + 16), cs = rd32le(cd + p + 20), us = rd32le(cd + p + 24), off = rd32le(cd + p + 42);
        uint32_t nl = rd16(cd + p + 28), step = 46 + nl + rd16(cd + p + 30) + rd16(cd + p + 32);
        if ((uint64_t)p + step > cds) goto bad;
        char name[512];
        snprintf(name, sizeof name, "%.*s", (int)(nl < sizeof name - 1 ? nl : sizeof name - 1), (const char *)cd + p + 46);
        p += step;
        if (nl == 0 || name[strlen(name) - 1] == '/') continue;  /* a folder entry */
        if (!safe_name(name) || us > (64u << 20) || cs > (64u << 20) || (total += us) > (3ull << 30)) { snprintf(err, en, "The .zip has an entry this game does not unpack: %.200s", name); goto out; }
        uint8_t lh[30];
        if ((int64_t)off + 30 > size || fseek(f, (long)off, SEEK_SET) || fread(lh, 1, 30, f) != 30 || rd32le(lh) != 0x04034b50) goto bad;
        if (fseek(f, (long)off + 30 + (long)rd16(lh + 26) + (long)rd16(lh + 28), SEEK_SET)) goto bad;
        uint8_t *cb = malloc(cs ? cs : 1), *ub = malloc(us ? us : 1);
        int ok = cb && ub && fread(cb, 1, cs, f) == cs;
        if (ok && meth == 0) ok = cs == us && (memcpy(ub, cb, us), 1);
        else if (ok && meth == 8) ok = us == 0 || stbi_zlib_decode_noheader_buffer((char *)ub, (int)us, (const char *)cb, (int)cs) == (int)us;
        else ok = 0;
        ok = ok && crc32_of(ub, us) == crc;
        char out[1400];
        snprintf(out, sizeof out, "%s/%s", dest, name);
        if (ok) { mkparents(out); ok = save_file(out, ub, us) == 0; }
        free(cb); free(ub);
        if (!ok) { snprintf(err, en, "A file in the .zip could not be unpacked (damaged or unsupported): %.200s", name); goto out; }
        SDL_SetAtomicInt(&g_pct, (int)(20 * (i + 1) / n));
    }
    rc = 0;
    goto out;
bad:
    snprintf(err, en, "The .zip could not be read (damaged, or not a .zip).");
out:
    free(tail); free(cd);
    fclose(f);
    return rc;
}

/* ---- the files of a folder (relative paths, '/' between parts) ---- */
typedef struct { char **p; int n, cap; size_t base; } flist_t;
static SDL_EnumerationResult SDLCALL list_cb(void *u, const char *dir, const char *name) {
    flist_t *l = u;
    char p[1400];
    if (name[0] == '.' || !strcmp(name, "__MACOSX")) return SDL_ENUM_CONTINUE;
    snprintf(p, sizeof p, "%s%s%s", dir, dir[0] && dir[strlen(dir) - 1] == '/' ? "" : "/", name);
    if (is_dir(p)) {
        int depth = 0;
        for (const char *q = p + l->base; *q; q++) depth += *q == '/';
        if (depth < 12) SDL_EnumerateDirectory(p, list_cb, l);
    } else if (l->n < 60000) {
        if (l->n == l->cap) { l->cap = l->cap ? l->cap * 2 : 4096; char **np = realloc(l->p, (size_t)l->cap * sizeof *np); if (!np) return SDL_ENUM_FAILURE; l->p = np; }
        const char *rel = p + l->base;
        while (*rel == '/') rel++;
        l->p[l->n] = strdup(rel);
        if (l->p[l->n]) { for (char *q = l->p[l->n]; *q; q++) if (*q == '\\') *q = '/'; l->n++; }
    }
    return SDL_ENUM_CONTINUE;
}
static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
static void list_free(flist_t *l) { for (int i = 0; i < l->n; i++) free(l->p[i]); free(l->p); memset(l, 0, sizeof *l); }

/* ---- a small CSV reader (quoted fields, "" inside quotes, a UTF-8 BOM) ---- */
static int csv_fields(const char *line, char *buf, size_t bn, char **f, int max) {
    int n = 0;
    size_t o = 0;
    const char *r = line;
    while (n < max && o + 1 < bn) {
        f[n++] = buf + o;
        int q = *r == '"';
        if (q) r++;
        for (;;) {
            if (!*r || *r == '\n' || *r == '\r') { buf[o] = 0; return n; }
            if (q && *r == '"' && r[1] == '"') { if (o + 2 < bn) buf[o++] = '"'; r += 2; continue; }
            if (q && *r == '"') { q = 0; r++; continue; }
            if (!q && *r == ',') { buf[o++] = 0; r++; break; }
            if (o + 2 < bn) buf[o++] = *r;
            r++;
        }
    }
    if (o < bn) buf[o] = 0;
    return n;
}
static int col_of(char **f, int n, const char *name) { for (int i = 0; i < n; i++) if (!strcmp(f[i], name)) return i; return -1; }

/* ---- names ---- */
static int kind_of(const char *n) {
    if (!strncmp(n, "fldchr", 6)) return 0;
    if (!strncmp(n, "mon", 3)) return 1;
    if (!strncmp(n, "mc", 2)) return 2;
    if (!strncmp(n, "btlbg", 5)) return 3;
    if (!strncmp(n, "efcimg3_", 8)) return 5;
    if (!strncmp(n, "efcimg", 6)) return 4;
    return 6;
}
static const char *const k_kind[CUSTOM_KINDS] = {"field", "monsters", "maps", "battle backgrounds", "effects", "titles", "other"};
const char *custom_kind_name(int k) { return k >= 0 && k < CUSTOM_KINDS ? k_kind[k] : ""; }
static int kind_of_category(const char *c, const char *name) {
    static const char *const cat[CUSTOM_KINDS] = {"Field", "Monsters", "Maps", "Backgrounds", "Battle", "Titles", "Misc"};
    for (int i = 0; i < CUSTOM_KINDS; i++) if (c && !strcmp(c, cat[i])) return i;
    return kind_of(name);
}
static int good_name(const char *n) {
    size_t L = strlen(n);
    if (!L || L > 48) return 0;
    for (const char *q = n; *q; q++) if (!((*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9') || *q == '_')) return 0;
    return 1;
}
static void add_name(char *buf, size_t n, int *count, const char *name) {
    (*count)++;
    size_t L = strlen(buf);
    if (L + strlen(name) + 3 < n) snprintf(buf + L, n - L, "%s%s", L ? ", " : "", name);
}
static void stem_of(const char *rel, char *out, size_t n) {
    const char *b = strrchr(rel, '/');
    b = b ? b + 1 : rel;
    snprintf(out, n, "%s", b);
    char *dot = strrchr(out, '.');
    if (dot) *dot = 0;
}
static int ends_ci(const char *s, const char *ext) {
    size_t a = strlen(s), b = strlen(ext);
    if (a < b) return 0;
    for (size_t i = 0; i < b; i++) if (tolower((unsigned char)s[a - b + i]) != ext[i]) return 0;
    return 1;
}

/* ---- the 1.2.0 texture a name replaces: its size (ICP header, or an INP's PNG padded to powers of two) ---- */
static int tex_size(void *obb, const char *name, int *tw, int *th) {
    char fn[80];
    snprintf(fn, sizeof fn, "%s.dat", name);
    size_t len = 0;
    uint8_t *d = ffobb_read(obb, fn, &len);
    if (!d) return -1;
    int ok = 0;
    if (len > 12 && !memcmp(d, "ICP", 3)) { *tw = d[8] | d[9] << 8; *th = d[10] | d[11] << 8; ok = *tw > 0 && *th > 0 && *tw <= 4096 && *th <= 4096; }
    else if ((len > 4 && !memcmp(d, "INP", 3)) || (len > 8 && !memcmp(d, "\x89PNG", 4))) {  /* INP, or a plain PNG (v30: 19 indexed effect sheets) */
        int w, h, nn, o = memcmp(d, "INP", 3) ? 0 : 4;
        if (stbi_info_from_memory(d + o, (int)(len - (size_t)o), &w, &h, &nn) && w > 0 && h > 0 && w <= 4096 && h <= 4096) {
            for (*tw = 1; *tw < w; ) *tw *= 2;
            for (*th = 1; *th < h; ) *th *= 2;
            ok = 1;
        }
    }
    free(d);
    return ok ? 0 : -1;
}

typedef struct { char **name; int n, cap; } nset_t;
static int nset_has(nset_t *s, const char *n) { for (int i = 0; i < s->n; i++) if (!strcmp(s->name[i], n)) return 1; return 0; }
static void nset_add(nset_t *s, const char *n) {
    if (s->n == s->cap) { s->cap = s->cap ? s->cap * 2 : 1024; char **p = realloc(s->name, (size_t)s->cap * sizeof *p); if (!p) return; s->name = p; }
    if ((s->name[s->n] = strdup(n))) s->n++;
}
static void nset_free(nset_t *s) { for (int i = 0; i < s->n; i++) free(s->name[i]); free(s->name); memset(s, 0, sizeof *s); }

static void png_cb(void *ctx, void *data, int size) { SDL_WriteIO((SDL_IOStream *)ctx, data, (size_t)size); }

/* one picture: checked and written to out/art/<name>.png; returns the kind used, or -1 (counted in the report) */
static int take_picture_as(void *obb, const char *path, const char *name, const char *as, const char *sha, const char *out, custom_report_t *r, nset_t *done);
static int take_picture(void *obb, const char *path, const char *name, const char *sha, int kind, const char *out, custom_report_t *r, nset_t *done) {
    int k = take_picture_as(obb, path, name, NULL, sha, out, r, done);
    if (k >= 0) { r->n[kind]++; r->total++; }
    return k >= 0 ? kind : -1;
}
/* as: the output name below out/art ("../variants/..." for a variant), NULL = name; returns 0 when written (the caller counts it) */
static int take_picture_as(void *obb, const char *path, const char *name, const char *as, const char *sha, const char *out, custom_report_t *r, nset_t *done) {
    const int kind = 2;
    if (nset_has(done, name)) return -1;  /* the first of two files with one name */
    int tw, th;
    if (!good_name(name) || tex_size(obb, name, &tw, &th)) { add_name(r->unknown, sizeof r->unknown, &r->nunknown, name); return -1; }
    size_t len = 0;
    uint8_t *d = SDL_LoadFile(path, &len);
    int iw, ih, nn;
    if (!d) { add_name(r->missing, sizeof r->missing, &r->nmissing, name); return -1; }  /* owner 12-19: listed, but not in the folder (a partial set) */
    if ( !stbi_info_from_memory(d, (int)len, &iw, &ih, &nn)) { SDL_free(d); add_name(r->damaged, sizeof r->damaged, &r->ndamaged, name); return -1; }
    if (sha && strlen(sha) == 64) {
        sha256_t s; char hex[65];
        sha256_init(&s); sha256_update(&s, d, len); sha256_hex(&s, hex);
        int same = 1;
        for (int i = 0; i < 64; i++) same &= tolower((unsigned char)sha[i]) == hex[i];
        if (!same) { SDL_free(d); add_name(r->damaged, sizeof r->damaged, &r->ndamaged, name); return -1; }
    }
    char dst[1400];
    snprintf(dst, sizeof dst, "%s/art/%s.png", out, as ? as : name);
    int ok = -1;
    if ((iw == tw && ih == th) || (iw <= tw && ih <= th && iw * 2 > tw && ih * 2 > th)) ok = save_file(dst, d, len);  /* as is / padded by pixpack */
    else if ((iw * 2 == tw && ih * 2 == th) || (iw * 2 <= tw && ih * 2 <= th && iw * 4 > tw && ih * 4 > th)) {
        /* half size (the i-mode style), of the texture or of the picture inside it: 2x nearest (pixpack pads the second) */
        const int bw = iw * 2, bh = ih * 2;
        uint8_t *px = stbi_load_from_memory(d, (int)len, &iw, &ih, &nn, 4), *big = px ? malloc((size_t)bw * bh * 4) : NULL;
        for (int y = 0; big && y < bh; y++)
            for (int x = 0; x < bw; x++) memcpy(big + ((size_t)y * bw + x) * 4, px + ((size_t)(y / 2) * iw + x / 2) * 4, 4);
        SDL_IOStream *io = big ? SDL_IOFromFile(dst, "wb") : NULL;
        if (io) { int w = stbi_write_png_to_func(png_cb, io, bw, bh, 4, big, bw * 4); ok = SDL_CloseIO(io) && w ? 0 : -1; }
        free(big);
        if (px) stbi_image_free(px);
    } else { SDL_free(d); add_name(r->size, sizeof r->size, &r->nsize, name); return -1; }
    SDL_free(d);
    if (ok) { add_name(r->damaged, sizeof r->damaged, &r->ndamaged, name); return -1; }
    nset_add(done, name);
    (void)kind;
    return 0;
}

int custom_unzip(const char *zip, const char *dest, char *err, size_t en) { return unzip_all(zip, dest, err, en); }  /* pixassets.c */
void custom_rm_tree(const char *p) { rm_tree(p); }
static int fail(custom_report_t *r, const char *msg) { snprintf(r->error, sizeof r->error, "%s", msg); rt_log("custom: %s\n", msg); return -1; }

int custom_import(const char *pick, custom_report_t *r) {
    memset(r, 0, sizeof *r);
    SDL_SetAtomicInt(&g_pct, 0);
    if (!pick || !*pick) return fail(r, "Nothing was chosen.");
    if (datadir_open() != 0) return fail(r, "The data folder could not be opened.");
    if (!datadir_ready(FFD_V120)) return fail(r, "Import the 1.2.0 game files first: the import checks each picture against them.");
    const char *root = datadir_root();
    char src[1300], unz[1300], tmp[1300], err[300] = "";
    snprintf(unz, sizeof unz, "%s/custom.unzip", root);
    snprintf(tmp, sizeof tmp, "%s/custom.new", root);
    rm_tree(unz); rm_tree(tmp);
    if (ends_ci(pick, ".zip") && is_file(pick)) {
        if (unzip_all(pick, unz, err, sizeof err)) { rm_tree(unz); return fail(r, err); }
        snprintf(src, sizeof src, "%s", unz);
    } else if (is_dir(pick)) snprintf(src, sizeof src, "%s", pick);
    else {  /* a file inside the folder: its folder */
        snprintf(src, sizeof src, "%s", pick);
        char *s = strrchr(src, '/'), *b = strrchr(src, '\\');
        if (b > s) s = b;
        if (s) *s = 0;
        if (!is_dir(src)) return fail(r, "The chosen folder could not be read.");
    }
    flist_t fl = {0};
    fl.base = strlen(src);
    SDL_EnumerateDirectory(src, list_cb, &fl);
    qsort(fl.p, (size_t)fl.n, sizeof *fl.p, cmp_str);
    ffd_paths_t pth;
    datadir_paths(FFD_V120, &pth);
    void *obb = ffobb_open(pth.obb);
    if (!obb) { list_free(&fl); rm_tree(unz); return fail(r, "The 1.2.0 game files could not be read."); }
    char p[1400];
    snprintf(p, sizeof p, "%s/art", tmp);
    SDL_CreateDirectory(p);
    nset_t done = {0}, keep = {0};
    /* a handoff: the shallowest Inventory.csv */
    const char *inv = NULL;
    int invd = 99;
    for (int i = 0; i < fl.n; i++) {
        const char *b = strrchr(fl.p[i], '/');
        if (strcmp(b ? b + 1 : fl.p[i], "Inventory.csv")) continue;
        int d = 0;
        for (const char *q = fl.p[i]; *q; q++) d += *q == '/';
        if (d < invd && d <= 2) { invd = d; inv = fl.p[i]; }
    }
    char base[1300];
    if (inv) {
        snprintf(base, sizeof base, "%s/%.*s", src, (int)(strrchr(inv, '/') ? strrchr(inv, '/') - inv : 0), inv);
        if (!strrchr(inv, '/')) snprintf(base, sizeof base, "%s", src);
        char kp[1400];
        snprintf(kp, sizeof kp, "%s/Keep-originals.csv", base);
        size_t kl = 0;
        char *kt = SDL_LoadFile(kp, &kl);
        int fcol = -1;
        for (char *line = kt, *nx; line && *line; line = nx) {
            nx = strchr(line, '\n'); if (nx) *nx++ = 0; else nx = line + strlen(line);
            if (!strncmp(line, "\xef\xbb\xbf", 3)) line += 3;
            static char fb[4096]; char *f[32]; int n = csv_fields(line, fb, sizeof fb, f, 32);
            if (fcol < 0) { fcol = col_of(f, n, "file"); continue; }
            if (fcol < n) { char nm[96]; stem_of(f[fcol], nm, sizeof nm); if (nm[0]) { nset_add(&keep, nm); add_name(r->kept, sizeof r->kept, &r->nkept, nm); } }
        }
        SDL_free(kt);
        snprintf(kp, sizeof kp, "%s/%s", src, inv);
        char *it = SDL_LoadFile(kp, &kl);
        int cf = -1, cc = -1, cs = -1, ct = -1, ch = -1, rows = 0, row = 0;
        for (char *q = it; q && *q; q++) rows += *q == '\n';
        for (char *line = it, *nx; line && *line; line = nx) {
            nx = strchr(line, '\n'); if (nx) *nx++ = 0; else nx = line + strlen(line);
            if (!strncmp(line, "\xef\xbb\xbf", 3)) line += 3;
            static char fb2[8192]; char *f[40]; int n = csv_fields(line, fb2, sizeof fb2, f, 40);
            if (cf < 0) { cf = col_of(f, n, "file"); cc = col_of(f, n, "category"); cs = col_of(f, n, "selection"); ct = col_of(f, n, "texture"); ch = col_of(f, n, "texture_sha256"); continue; }
            if (cf < 0 || ct < 0 || cf >= n) continue;
            char nm[96];
            stem_of(f[cf], nm, sizeof nm);
            SDL_SetAtomicInt(&g_pct, 20 + 75 * ++row / (rows ? rows : 1));
            if (nset_has(&keep, nm)) continue;
            if ((cs >= 0 && cs < n && !strcmp(f[cs], "Hold")) || (ct < n && !strncmp(f[ct], "Review/", 7))) { add_name(r->held, sizeof r->held, &r->nheld, nm); continue; }
            if (ct >= n || !f[ct][0]) continue;
            if (strstr(f[ct], "..")) continue;
            snprintf(p, sizeof p, "%s/%s", base, f[ct]);
            take_picture(obb, p, nm, ch >= 0 && ch < n ? f[ch] : NULL, kind_of_category(cc >= 0 && cc < n ? f[cc] : NULL, nm), tmp, r, &done);
        }
        SDL_free(it);
        /* owner 12-18 (v30): Variants/<set>/Map-assignments.csv: scenario, map, slot_zero_based, sheet, texture, texture_sha256: a sheet's
         * own version on one map, to custom/variants/<scenario>_<map>_<slot>_<name>.png (pixpack picks it while that map loads) */
        for (int i = 0; i < fl.n; i++) {
            const char *b = strrchr(fl.p[i], '/');
            if (strcmp(b ? b + 1 : fl.p[i], "Map-assignments.csv") || strncmp(fl.p[i] + (inv && strrchr(inv, '/') ? (size_t)(strrchr(inv, '/') - inv) + 1 : 0), "Variants/", 9)) continue;
            snprintf(kp, sizeof kp, "%s/%s", src, fl.p[i]);
            char *vt = SDL_LoadFile(kp, &kl);
            int vs = -1, vm = -1, vk = -1, vn = -1, vx = -1, vh = -1;
            for (char *line = vt, *nx; line && *line; line = nx) {
                nx = strchr(line, '\n'); if (nx) *nx++ = 0; else nx = line + strlen(line);
                if (!strncmp(line, "\xef\xbb\xbf", 3)) line += 3;
                static char fb3[4096]; char *f[16]; int n = csv_fields(line, fb3, sizeof fb3, f, 16);
                if (vs < 0) { vs = col_of(f, n, "scenario"); vm = col_of(f, n, "map"); vk = col_of(f, n, "slot_zero_based"); vn = col_of(f, n, "sheet");
                              vx = col_of(f, n, "texture"); vh = col_of(f, n, "texture_sha256"); if (vs < 0) break; continue; }
                if (vs >= n || vm >= n || vk >= n || vn >= n || vx < 0 || vx >= n || strstr(f[vx], "..")) continue;
                char nm[96], vname[160];
                stem_of(f[vn], nm, sizeof nm);
                snprintf(vname, sizeof vname, "../variants/%d_%d_%d_%s", atoi(f[vs]), atoi(f[vm]), atoi(f[vk]), nm);
                snprintf(p, sizeof p, "%s/%s", base, f[vx]);
                char vd[1400];
                snprintf(vd, sizeof vd, "%s/variants", tmp);
                SDL_CreateDirectory(vd);
                nset_t once = {0};  /* the variant's own name set: it may share its sheet name with the default */
                if (take_picture_as(obb, p, nm, vname, vh >= 0 && vh < n ? f[vh] : NULL, tmp, r, &once) >= 0) r->nvariants++;
                nset_free(&once);
            }
            SDL_free(vt);
        }
        /* owner 12-19 (v30 Menu-styles): the two i-mode styles to custom/styles/<thin|thick>/: the i-mode UI sheet (sized as the game's
         * sysimg0_0, from Shared/i-mode/Stock-layout), Bands.csv (the window fill) and Frame.png (the frame tile). Original 1.2.0 = the art above */
        static const char *const sty[2][2] = {{"thin", "i-mode-thin"}, {"thick", "i-mode-thick"}};
        for (int k = 0; k < 2; k++) {
            char sd[1400], sv[160], q[1400];
            snprintf(p, sizeof p, "%s/Menu-styles/Shared/i-mode/Stock-layout/sysimg0_0.png", base);
            if (!SDL_GetPathInfo(p, NULL)) break;
            snprintf(sd, sizeof sd, "%s/styles", tmp); SDL_CreateDirectory(sd);
            snprintf(sd, sizeof sd, "%s/styles/%s", tmp, sty[k][0]); SDL_CreateDirectory(sd);
            snprintf(sv, sizeof sv, "../styles/%s/sysimg0_0", sty[k][0]);
            if (k == 1) {  /* thick: its 32 x 32 Frame.png pasted at (224, 224) of the sheet (pixpack_thick_rects points window skin 0x14 there) */
                size_t sl = 0, fl2 = 0;
                int iw, ih, fw, fh, nn;
                void *sd0 = SDL_LoadFile(p, &sl);
                snprintf(q, sizeof q, "%s/Menu-styles/%s/Frame.png", base, sty[k][1]);
                void *fd0 = SDL_LoadFile(q, &fl2);
                uint8_t *sp = sd0 ? stbi_load_from_memory(sd0, (int)sl, &iw, &ih, &nn, 4) : NULL, *fp = fd0 ? stbi_load_from_memory(fd0, (int)fl2, &fw, &fh, &nn, 4) : NULL;
                int pasted = 0;
                if (sp && fp && iw == 256 && ih == 256 && fw == 32 && fh == 32) {
                    for (int y = 0; y < 32; y++) memcpy(sp + ((size_t)(224 + y) * 256 + 224) * 4, fp + (size_t)y * 32 * 4, 32 * 4);
                    snprintf(q, sizeof q, "%s/styles/thick-src.png", tmp);
                    SDL_IOStream *io = SDL_IOFromFile(q, "wb");
                    if (io) { int w = stbi_write_png_to_func(png_cb, io, 256, 256, 4, sp, 256 * 4); pasted = SDL_CloseIO(io) && w; }
                }
                if (sp) stbi_image_free(sp);
                if (fp) stbi_image_free(fp);
                SDL_free(sd0); SDL_free(fd0);
                if (!pasted) continue;
                snprintf(p, sizeof p, "%s", q);
            }
            nset_t once = {0};
            int ok = take_picture_as(obb, p, "sysimg0_0", sv, NULL, tmp, r, &once) >= 0;
            nset_free(&once);
            if (k == 1) remove(p);
            static const char *const extra[2] = {"Bands.csv", "Frame.png"};
            for (int e = 0; ok && e < 2; e++) {
                size_t len = 0;
                snprintf(q, sizeof q, "%s/Menu-styles/%s/%s", base, sty[k][1], extra[e]);
                void *d = SDL_LoadFile(q, &len);
                snprintf(q, sizeof q, "%s/%s", sd, extra[e]);
                if (!d || save_file(q, d, len) != 0) ok = 0;
                SDL_free(d);
            }
            if (ok) r->nstyles++;
        }
    } else {
        for (int i = 0; i < fl.n; i++) {
            SDL_SetAtomicInt(&g_pct, 20 + 75 * (i + 1) / fl.n);
            if (!ends_ci(fl.p[i], ".png") || !strncmp(fl.p[i], "Review/", 7) || strstr(fl.p[i], "/Review/")) continue;
            char nm[96];
            stem_of(fl.p[i], nm, sizeof nm);
            snprintf(p, sizeof p, "%s/%s", src, fl.p[i]);
            take_picture(obb, p, nm, NULL, kind_of(nm), tmp, r, &done);
        }
    }
    {   /* issue #18 (owner 12-20): the menu / save-list strips (fldchr<id>_<k>_1) from the set's character sheets, where it has none */
        char ad[1400];
        snprintf(ad, sizeof ad, "%s/art", tmp);
        int np = pix2010_portraits(obb, ad, NULL);
        if (np) rt_log("custom: %d menu portraits made from the character sheets\n", np);
        char cd[1400];  /* owner 12-20 (via ORCH): Pixel Mode > Colours for the player's art too (custom/c120) */
        snprintf(cd, sizeof cd, "%s/c120", tmp);
        pix2010_colours_art(obb, ad, cd);
    }
    ffobb_close(obb);
    /* the font: the first .ttf / .otf (by path) that reads, outside Review/ */
    for (int i = 0; i < fl.n; i++) {
        if (!(ends_ci(fl.p[i], ".ttf") || ends_ci(fl.p[i], ".otf")) || strstr(fl.p[i], "Review/")) continue;
        r->nfonts++;
        if (r->font[0]) continue;
        char fam[96]; int nc = 0;
        snprintf(p, sizeof p, "%s/%s", src, fl.p[i]);
        if (font_probe(p, fam, sizeof fam, &nc)) { char nm[96]; stem_of(fl.p[i], nm, sizeof nm); add_name(r->damaged, sizeof r->damaged, &r->ndamaged, nm); continue; }
        size_t len = 0;
        void *d = SDL_LoadFile(p, &len);
        const char *b = strrchr(fl.p[i], '/');
        char dst[1400], fd[1400];
        snprintf(fd, sizeof fd, "%s/fonts", tmp);
        SDL_CreateDirectory(fd);
        snprintf(dst, sizeof dst, "%s/%s", fd, b ? b + 1 : fl.p[i]);
        if (d && save_file(dst, d, len) == 0) { snprintf(r->font, sizeof r->font, "%s", fam[0] ? fam : (b ? b + 1 : fl.p[i])); r->font_chars = nc; }
        SDL_free(d);
    }
    list_free(&fl);
    nset_free(&done); nset_free(&keep);
    rm_tree(unz);
    if (!r->total && !r->font[0]) { rm_tree(tmp); return fail(r, "No pictures or fonts this game uses were found there."); }
    /* the record: what was used and skipped (the summary shows the first names) */
    snprintf(p, sizeof p, "%s/import.txt", tmp);
    FILE *f = fopen(p, "wb");
    if (f) {
        fprintf(f, "source %s\npictures %d\nmap variants %d\nmenu styles %d\n", pick, r->total, r->nvariants, r->nstyles);
        for (int k = 0; k < CUSTOM_KINDS; k++) fprintf(f, "  %s %d\n", k_kind[k], r->n[k]);
        fprintf(f, "font %s (%d characters)\nkept %d: %s\nheld %d: %s\nunknown %d: %s\nsize %d: %s\ndamaged %d: %s\nmissing %d: %s\n", r->font[0] ? r->font : "none",
                r->font_chars, r->nkept, r->kept, r->nheld, r->held, r->nunknown, r->unknown, r->nsize, r->size, r->ndamaged, r->damaged, r->nmissing, r->missing);
        fclose(f);
    }
    rm_tree(custom_dir());
    if (!SDL_RenamePath(tmp, custom_dir())) { rm_tree(tmp); return fail(r, "The pictures could not be saved in the data folder."); }
    SDL_SetAtomicInt(&g_pct, 100);
    rt_log("custom: imported %d pictures, font \"%s\"; skipped kept %d held %d unknown %d size %d damaged %d missing %d\n", r->total, r->font, r->nkept, r->nheld,
           r->nunknown, r->nsize, r->ndamaged, r->nmissing);
    return 0;
}
