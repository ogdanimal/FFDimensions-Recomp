/* bestiary.h: the book (bstdata.c, read once, on a thread of its own), what was met (bstseen.c), the battle's notes (bstnote.h). docs/decomp/BESTIARY-DATA.md on
 * the decomp branch. In a Rift the reader sees the files as the run has changed them (overlay.h), so places and drops are the run's */
#define _GNU_SOURCE
#include "win32.h"
#include "bestiary.h"
#include "bstcount.h"
#include "bstdata.h"
#include "bstnote.h"
#include "bstold.h"
#include "bstseen.h"
#include "edgeload.h"
#include "fourjob.h"
#include "jobart.h"
#include "mapnow.h"
#include "mapplace.h"
#include "mapseen.h"
#include "overlay.h"
#include "pixpack.h"
#include "testhooks.h"
#include "wsaxis.h"
#include "../host/settings.h"
#include "../third_party/stb/stb_image.h"
#include <ctype.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <pthread.h>
#include <unistd.h>
#endif

void rt_log(const char *fmt, ...);
int langpack_active(void);
uint8_t *langpack_patch(const uint8_t *t, size_t limit, int per, int nlang, int lang, size_t *out_len);

/* ---- the book */
static bd_book g_book;
static atomic_int g_state;             /* 0 not asked for, 1 being read, 2 there, 3 cannot be read */
static uint8_t *read_run(void *u, const char *name, size_t *len) {  /* a file as this run has it */
    int64_t at;
    size_t n;
    uint8_t *b = ffobb_read(u, name, len);
    if (!b || !ov_digest()) return b;
    int bad = ffobb_find(u, name, &at, &n) || n != *len;
    for (size_t i = 0; i < *len; i++) b[i] ^= 0x14;  /* (the changes are laid over the bytes as they are in the archive) */
    if (!bad) bad = ov_apply_quiet(at, b, n);
    for (size_t i = 0; i < *len; i++) b[i] ^= 0x14;
    if (bad) { free(b); return NULL; }
    return b;
}
/* a map without a name of its own takes the first one of its hundred, else that of a map a way leads in from or out to ("World of Light"), if need be over another such map */
static void name_the_rest(void *obb) {
    for (int c = 0; c < 16; c++) {
        int any = 0, n = 0, more = 1;
        const int all = g_book.nentry ? g_book.entry[g_book.nentry - 1].site + g_book.entry[g_book.nentry - 1].nsite : 0;
        for (int i = 0; i < all; i++) any |= g_book.site[i].scen == c && !g_book.site[i].name;
        md_map *m = any ? md_load(read_run, obb, c, 0, 9999, &n) : NULL;
        for (int i = 0; i < n; i++) for (int k = 0; k < n && !m[i].name; k++) if (m[k].id / 100 == m[i].id / 100) m[i].name = m[k].name;
        for (int turn = 0; turn < 5 && more; turn++) {
            more = 0;
            for (int i = 0; i < n; i++) for (int k = 0; k < m[i].nexit; k++) for (int j = 0; j < n; j++) {
                if (m[j].id != m[i].exit[k].to || !m[i].name == !m[j].name) continue;
                if (m[i].name) m[j].name = m[i].name; else m[i].name = m[j].name;
                more = 1;
            }
        }
        for (int i = 0; i < all; i++) for (int j = 0; j < n && g_book.site[i].scen == c && !g_book.site[i].name; j++) if (m[j].id == g_book.site[i].map) g_book.site[i].name = (uint16_t)m[j].name;
        md_free(m, n);
    }
}
static void *read_book(void *u) {
    (void)u;
    void *obb = ffobb_open(edge_obb());
    const int ok = obb && bd_read(&g_book, read_run, obb);
    if (ok) name_the_rest(obb);
    if (obb) ffobb_close(obb);
    if (ok) rt_log("bestiary: %d monsters\n", g_book.nentry); else rt_log("bestiary: the game's files cannot be read\n");
    atomic_store(&g_state, ok ? 2 : 3);
    return NULL;
}
static void begin(void) {
    int none = 0;
    pthread_t t;
    if (!edge_obb()[0] || !atomic_compare_exchange_strong(&g_state, &none, 1)) return;
    if (pthread_create(&t, NULL, read_book, NULL)) read_book(NULL); else pthread_detach(t);
}
static int there(void) { begin(); return atomic_load(&g_state) == 2; }

/* ---- the texts: a section of system_message.dat in the game's language now */
typedef struct { uint8_t *own; const char **s; int n; } texts;
static texts g_mon, g_item, g_sys, g_map, g_map_ja;
static int g_lang = -2, g_es;
static unsigned g_own_change;          /* language, art, places */
static uint8_t *g_peek;                /* an entry each: shown because the player asked for it on the page (owner 12-30); forgotten when the page closes */
static void texts_free(texts *t) { free(t->own); free(t->s); memset(t, 0, sizeof *t); }
static void texts_read(texts *t, int sec, int per, int lang) {
    const uint8_t *m = g_book.msg;
    texts_free(t);
#define LE(p) ((size_t)(p)[0] | (size_t)(p)[1] << 8 | (size_t)(p)[2] << 16 | (size_t)(p)[3] << 24)
    size_t at = LE(m + 4 + 4 * sec), end = sec + 1 < 15 ? LE(m + 8 + 4 * sec) : g_book.nmsg, n = 0;
#undef LE
    if (end > g_book.nmsg || at + 2 > end) return;
    const uint8_t *b = m + at;
    size_t len = end - at;
    if (g_es && lang && (t->own = langpack_patch(b, len, per, BD_LANGS, 1, &n))) { b = t->own; len = n; }
    const int count = b[0] << 8 | b[1];
    if (!(t->s = calloc((size_t)count + 1, sizeof *t->s))) return;
    at = 2;
    for (int i = 0; i < count; i++) for (int l = 0; l < BD_LANGS; l++) for (int k = 0; k < per; k++) {
        const size_t q = len - at >= 3 ? (size_t)(b[at] << 8 | b[at + 1]) : len;
        if (q > len || len - at < q + 3 || b[at + 2 + q]) { texts_free(t); return; }
        if (!k && (l == lang || (l == 1 && lang > 1))) t->s[i] = (const char *)b + at + 2;
        at += q + 3;
    }
    t->n = count;
}
static char g_el[8][40];
static const char *const k_element[8] = {"Fire", "Ice", "Lightning", "Dark", "Light", "Wind", "Earth", "Water"};
static void elements(void) {  /* Libra's eight sentences, "Weak to fire.": what differs between them is the word */
    enum { FIRST = 0x110 };
    size_t pre = 0, post = 0, len[8], least = ~(size_t)0;
    for (int i = 0; i < 8; i++) snprintf(g_el[i], sizeof g_el[i], "%s", k_element[i]);
    if (g_sys.n < FIRST + 8) return;
    const char *const *s = g_sys.s + FIRST;
    if (g_es) {  /* "Débil al fuego.", "Débil a la luz.": the last word, without its article */
        for (int i = 0; i < 8; i++) {
            const char *w = strrchr(s[i], ' ');
            const size_t n = w ? strcspn(++w, ".") : 0;
            if (!n || n >= sizeof g_el[i]) continue;
            snprintf(g_el[i], sizeof g_el[i], "%.*s", (int)n, w);
            g_el[i][0] = (char)toupper((unsigned char)g_el[i][0]);
        }
        return;
    }
    for (int i = 0; i < 8; i++) { len[i] = strlen(s[i]); if (len[i] < least) least = len[i]; }
    for (int ok = 1; ok && pre < least; pre += ok) for (int i = 1; i < 8; i++) ok &= s[i][pre] == s[0][pre];
    while (pre && (s[0][pre] & 0xc0) == 0x80) pre--;
    for (int ok = 1; ok && post < least - pre; post += ok) for (int i = 1; i < 8; i++) ok &= s[i][len[i] - 1 - post] == s[0][len[0] - 1 - post];
    while (post && (s[0][len[0] - post] & 0xc0) == 0x80) post--;
    for (int i = 0; i < 8; i++) {
        const size_t n = len[i] - pre - post;
        if (!n || n >= sizeof g_el[i]) return;
        snprintf(g_el[i], sizeof g_el[i], "%.*s", (int)n, s[i] + pre);
        g_el[i][0] = (char)toupper((unsigned char)g_el[i][0]);
    }
}
/* 1.1.3's English calls most rooms only "B1F" or "Engine Room", next to a map where that is plain. The Japanese names are whole: "place, wide space, room". So the place
 * is the English name of the map that is only called so, or what stands before the floor in the name of another floor there ("Cave of Fulmination B1F") */
static char (*g_place)[96];
static size_t before(const char *ja) { const char *p = strstr(ja, "\xe3\x80\x80"); return p ? (size_t)(p - ja) : 0; }
static void short_names(void) {
    int is = 0, base;
    free(g_place); g_place = NULL;
    for (int i = 0; g_lang == 1 && i < g_map.n; i++) is += g_map.s[i][0] && mp_floor(g_map.s[i], &base) && !base;
    if (is < 10 || g_map_ja.n != g_map.n || !(g_place = calloc((size_t)g_map.n, sizeof *g_place))) return;
    for (int i = 0; i < g_map.n; i++) {
        const char *const s = g_map.s[i], *const ja = g_map_ja.s[i], *of = NULL;
        const size_t k = before(ja);
        int n = 0;
        for (int pass = 0; pass < 2 && k && !of; pass++) for (int j = 0; j < g_map.n && !of; j++) {
            if (strncmp(g_map_ja.s[j], ja, k)) continue;
            if (!pass) { if (!g_map_ja.s[j][k]) n = (int)strlen(of = g_map.s[j]); }
            else if (before(g_map_ja.s[j]) == k && mp_floor(g_map.s[j], &base) && base) { of = g_map.s[j]; n = base; }
        }
        while (of && n && (of[n - 1] == ' ' || of[n - 1] == ':')) n--;
        char word[7];
        snprintf(word, sizeof word, "%.*s", n, of ? of : "");  /* (it is in there already: "Outside Highwind Tower", "Mt. Gulg: Base") */
        if (n && !strstr(s, word) && !strchr(s, ':')) snprintf(g_place[i], sizeof g_place[i], "%.*s %s", n, of, s);
    }
}
static int texts_now(void) {
    if (!there()) return 0;
    const int l = mapnow_lang(), es = langpack_active(), lang = l >= 0 && l < BD_LANGS ? l : 1;
    if (lang == g_lang && es == g_es) return 1;
    g_lang = lang; g_es = es; g_own_change++;
    texts_read(&g_mon, 12, 1, lang); texts_read(&g_item, 6, 2, lang); texts_read(&g_sys, 0, 1, lang); texts_read(&g_map, 10, 1, lang); texts_read(&g_map_ja, 10, 1, 0);
    elements();
    short_names();
    return 1;
}
static const char *text(const texts *t, int i) { return i >= 0 && i < t->n && t->s[i] ? t->s[i] : ""; }

/* ---- the list */
static int g_open;
/* TEST FFD_BST_ALL=1: everything met, every place known; 2: every third monster, half of the places. The player's list is neither used nor written then */
static int test_all(void) { static int all = -1; if (all < 0) { const char *t = test_getenv("FFD_BST_ALL"); all = t ? atoi(t) : 0; } return all; }
static int bits(int rec) {
    const int all = test_all(), e = rec < g_book.nrec ? g_book.entry_of[rec] : -1;
    return !all ? bs_bits(rec) : all == 1 || e % 3 == 0 ? BS_MET | (rec % 2 ? BS_BEATEN : 0) | (bs_bits(rec) & BS_LOOKED) | (rec % 5 ? BS_LOOKED : 0) : 0;
}
static int been(const bd_site *s) { return test_all() ? test_all() == 1 || s->name % 2 : bs_visited(s->scen, s->map) || mapseen_was(s->scen, s->map); }
static void keep(void) { if (!test_all()) { bs_commit(); bc_commit(); } }
static void places_kept(void) {  /* what this save has visited counts for all of them */
    for (int i = 0; i < g_book.nentry; i++)
        for (int k = 0; k < g_book.entry[i].nsite; k++) { const bd_site *s = &g_book.site[g_book.entry[i].site + k]; if (mapseen_was(s->scen, s->map)) bs_visit(s->scen, s->map); }
}
/* what the loaded save proves: read when the page opens (the party stands on a map then). Never while drawing */
static uint8_t g_story[BS_RECS];
int bst_show(void) { const int s = g_settings.bestiary_show; return s < 0 || s >= BST_SHOWS ? BST_SHOW_MET : s; }
int bst_story_off(void) { const fj_settings_t *run = fj_lock_settings(); return run && (run->foes || run->boxes || run->bosses); }
static void proved(void *u, int rec, int beaten) { ((uint8_t *)u)[rec] |= (uint8_t)(BS_MET | (beaten ? BS_BEATEN : 0)); }
static void story_read(void) {
    static uint8_t now[BS_RECS];
    memset(now, 0, sizeof now);
    if (bst_show() == BST_SHOW_STORY && !bst_story_off()) bo_read(mapnow_flag, proved, now);  /* (a Rift with other monsters at the story's places: the flags prove nothing) */
    if (memcmp(now, g_story, sizeof now)) { memcpy(g_story, now, sizeof now); g_own_change++; }
}
int bst_open(void) {
    begin();
    while (atomic_load(&g_state) == 1) usleep(1000);
    if (!texts_now()) return 0;
    if (!g_open) { g_open = 1; places_kept(); story_read(); }
    return 1;
}
void bst_close(void) { g_open = 0; if (g_peek) { free(g_peek); g_peek = NULL; g_own_change++; } keep(); }
unsigned bst_change(void) {
    static unsigned art, now;
    static int show = -1;
    if (show != bst_show()) { show = bst_show(); now++; if (g_open) story_read(); }
    const unsigned a = pixpack_example_key() * 2u + (unsigned)bst_art();
    if (g_open) texts_now();
    if (a != art) { art = a; now++; }
    return now + g_own_change + bs_change() + bc_change() + (unsigned)there();
}
int bst_count(void) { return there() ? g_book.nentry : 0; }
static const bd_entry *entry(int e) { return there() && e >= 0 && e < g_book.nentry ? &g_book.entry[e] : NULL; }
static int seen(const bd_entry *x) {  /* the record met last, -1 = none was */
    int best = -1;
    for (int i = 0; x && i < x->nrec; i++) { const int r = g_book.of[x->rec + i]; if (bits(r) & BS_MET && (best < 0 || bs_when(r) > bs_when(best))) best = r; }
    return best;
}
static int fake_count(int r) { return r % 2 * (r * 7 % 1200); }
enum { X_BEATEN = 1, X_MARKED = 2, X_STORY = 4, X_PROVEN = 8 };
static int state(const bd_entry *x) {
    int s = 0;
    for (int i = 0; i < x->nrec; i++) {
        const int r = g_book.of[x->rec + i];
        if (bits(r) & BS_BEATEN || (!test_all() && bc_count(r))) s |= X_BEATEN;
        if (bc_marked(r)) s |= X_MARKED;
        if (g_story[r] & BS_MET) s |= X_STORY;
        if (g_story[r] & BS_BEATEN) s |= X_PROVEN;
    }
    return s;
}
static int own(const bd_entry *x) {
    if (!x) return 0;
    const int s = state(x), show = bst_show();
    return s & X_MARKED || (show == BST_SHOW_DEFEATED ? s & X_BEATEN : seen(x) >= 0 || (show == BST_SHOW_STORY && s & X_STORY)) ? 1 : 0;
}
static int peeked(const bd_entry *x) { return g_peek && g_peek[x - g_book.entry]; }
int bst_peek(int e) {
    int new = 0;
    if (!there() || e >= g_book.nentry || (!g_peek && !(g_peek = calloc((size_t)g_book.nentry, 1)))) return 0;
    for (int i = e < 0 ? 0 : e; i < (e < 0 ? g_book.nentry : e + 1); i++) { new |= !g_peek[i]; g_peek[i] = 1; }
    g_own_change += new != 0;
    return new;
}
static int shown(const bd_entry *x) {  /* the record the list shows for it, -1 = "???": the one met last; never met: its first one, or the one the story knows */
    if (!x || (bst_show() != BST_SHOW_ALL && !own(x) && !peeked(x))) return -1;
    int r = seen(x);
    for (int i = 0; r < 0 && i < x->nrec; i++) if (g_story[g_book.of[x->rec + i]] & BS_MET) r = g_book.of[x->rec + i];
    return r >= 0 ? r : g_book.of[x->rec];
}
static int g_nseen, g_nown, g_nkept;
static void both_counts(void) {  /* counted again only when something has changed */
    static unsigned at[3];
    static int show = -1;
    const unsigned now[3] = {bs_change(), bc_change(), g_own_change};
    if (!memcmp(at, now, sizeof now) && show == bst_show()) return;
    memcpy(at, now, sizeof now); show = bst_show();
    g_nseen = g_nown = g_nkept = 0;
    for (int e = 0; e < g_book.nentry; e++) {
        const bd_entry *x = &g_book.entry[e];
        const int met = seen(x) >= 0;
        g_nseen += met; g_nown += own(x); g_nkept += met || state(x) & (X_BEATEN | X_MARKED);
    }
}
int bst_met(void) { if (!there()) return 0; both_counts(); return g_nseen; }
int bst_kept(void) { if (!there()) return 0; both_counts(); return g_nkept; }
int bst_owned(void) { if (!there()) return 0; both_counts(); return g_nown; }
int bst_own(int e) { return own(entry(e)); }
int bst_any(void) { return bst_met() > 0 || bc_any(); }
const char *bst_kind(int b) { static const char *const k[8] = {"Dragon", "Machine", "Demon", "Plant", "Construct", "Beast", "Human", "Undead"}; return k[b & 7]; }
const char *bst_element(int b) { return g_el[b & 7][0] ? g_el[b & 7] : k_element[b & 7]; }
const char *bst_name(int e) { const int r = seen(entry(e)); return r >= 0 && texts_now() ? text(&g_mon, r) : NULL; }

/* places: maps with the same name are one */
static const char *place_name(const bd_site *s) { return g_place && s->name < g_map.n && g_place[s->name][0] ? g_place[s->name] : s->name ? mapnow_name(s->name) : ""; }
static int place_at(const bd_entry *x, int want, int *known, int *hidden, const bd_site **site) {  /* the want-th known one */
    enum { MOST = 128 };
    const char *name[MOST];
    uint8_t seen[MOST];
    const bd_site *first[MOST];
    int n = 0, k = 0;
    for (int i = 0; i < x->nsite; i++) {
        const bd_site *s = &g_book.site[x->site + i];
        const char *t = place_name(s);
        const int v = been(s) || peeked(x);
        int j = 0;
        while (j < n && strcmp(name[j], t)) j++;
        if (!*t || j == MOST) continue;
        if (j == n) { name[n] = t; seen[n] = 0; first[n++] = s; }
        if (v && !seen[j]) { seen[j] = 1; first[j] = s; }
    }
    if (known) *known = *hidden = 0;
    for (int j = 0; j < n; j++) {
        if (known) { if (seen[j]) ++*known; else ++*hidden; }
        if (seen[j] && k++ == want) { *site = first[j]; return 1; }
    }
    return 0;
}
static void count_of(const bd_entry *x, bst_entry *o) {
    int n = 0;
    for (int i = 0; i < x->nrec; i++) { const int r = g_book.of[x->rec + i]; n += test_all() ? bits(r) & BS_BEATEN ? fake_count(r) : 0 : bc_count(r); }
    const int s = state(x);
    o->count = n < BC_MOST ? n : BC_MOST;
    o->beaten = s & X_BEATEN ? 1 : 0; o->marked = s & X_MARKED ? 1 : 0; o->proven = s & X_PROVEN ? 1 : 0;
    o->own = (uint8_t)own(x); o->seen = seen(x) >= 0;
}
const char *bst_example(int i) {
    if (!texts_now()) return "";
    int n = 0;
    for (int e = 0; e < g_book.nentry; e++) {
        const int r = g_book.of[g_book.entry[e].rec];
        if (!!bd_boss(&g_book, r) == (i == 2) && (i == 2 || n++ == (i == 3 ? 2 : i))) return text(&g_mon, r);
    }
    return "";
}
int bst_mark(int e, int on) {
    const bd_entry *x = entry(e);
    const int s = x ? state(x) : X_BEATEN;
    if (s & X_BEATEN || !(s & X_MARKED) == !on) return 0;
    if (on) bc_mark(g_book.of[x->rec], 1); else for (int i = 0; i < x->nrec; i++) bc_mark(g_book.of[x->rec + i], 0);
    keep();
    return 1;
}
static uint32_t num(int r, int at, int n) { return bd_num(&g_book, r, at, n); }
void bst_get(int e, bst_entry *o) {
    memset(o, 0, sizeof *o);
    o->number = e + 1;
    const bd_entry *x = entry(e);
    const int r = shown(x);
    if (r < 0 || !texts_now()) return;
    o->met = 1;
    count_of(x, o);
    o->fresh = o->seen;
    for (int i = 0; i < x->nrec; i++) if (bits(g_book.of[x->rec + i]) & BS_LOOKED) o->fresh = 0;
    o->boss = (uint8_t)bd_boss(&g_book, r);
    o->name = text(&g_mon, r);
    o->level = (int)num(r, BD_LEVEL, 1); o->hp = (int)num(r, BD_HP, 4); o->exp = (int)num(r, BD_EXP, 4); o->gil = (int)num(r, BD_GIL, 4); o->ap = (int)num(r, BD_AP, 1);
    o->attack = (int)num(r, BD_ATTACK, 1); o->defense = (int)num(r, BD_DEFENSE, 1); o->magic_defense = (int)num(r, BD_MDEFENSE, 1); o->evade = (int)num(r, BD_EVADE, 1);
    o->kind = (uint8_t)num(r, BD_KIND, 1); o->weak = (uint8_t)num(r, BD_WEAK, 1); o->half = (uint8_t)num(r, BD_HALF, 1); o->none = (uint8_t)num(r, BD_NONE, 1); o->absorb = (uint8_t)num(r, BD_ABSORB, 1);
    o->weak &= (uint8_t)~(o->none | o->absorb); o->half &= (uint8_t)~(o->none | o->absorb);  /* what counts in the end (BattleClass::CalcElementPoint 0x39e54c): Avenger is weak to all and absorbs all, so all heals it */
    const int chance = (int)num(r, BD_CHANCE, 1), w[2] = {(int)num(r, BD_DROP1, 1), (int)num(r, BD_DROP2, 1)};
    for (int i = 0; i < 2; i++) {
        const int item = (int)num(r, (i ? BD_DROP2 : BD_DROP1) + 1, 2), p = (chance * w[i] * 100 + 255 * (w[0] + w[1]) / 2) / (255 * (w[0] + w[1] + !(w[0] + w[1])));
        if (!item || !w[i] || !chance) continue;
        if (o->ndrop && o->drop[0].item == text(&g_item, item)) { o->drop[0].percent += p; continue; }
        o->drop[o->ndrop].item = text(&g_item, item); o->drop[o->ndrop++].percent = p > 1 ? p : 1;
    }
    if (num(r, BD_STEAL, 1) && num(r, BD_STEAL + 1, 2)) o->steal = text(&g_item, (int)num(r, BD_STEAL + 1, 2));
    const bd_site *s;
    place_at(x, -1, &o->nknown, &o->nhidden, &s);
    for (int i = 0; i < x->nrec; i++) {  /* those that are the same in all numbers are one form */
        const int q = g_book.of[x->rec + i];
        int k = 0;
        while (k < i && memcmp(g_book.rec + g_book.of[x->rec + k] * BD_BYTES, g_book.rec + q * BD_BYTES, BD_BYTES)) k++;
        o->nform += k == i;
        if (!memcmp(g_book.rec + q * BD_BYTES, g_book.rec + r * BD_BYTES, BD_BYTES) && !o->form) o->form = o->nform;
    }
}
void bst_looked(int e) { const bd_entry *x = entry(e); for (int i = 0; x && i < x->nrec; i++) if (bs_bits(g_book.of[x->rec + i]) & BS_MET) bs_note(g_book.of[x->rec + i], BS_LOOKED); }
const char *bst_place(int e, int k) {
    const bd_entry *x = entry(e);
    const bd_site *s;
    return k >= 0 && shown(x) >= 0 && place_at(x, k, NULL, NULL, &s) ? place_name(s) : NULL;
}

/* ---- pictures */
typedef struct { uint8_t *px; int w, h; } image;
static uint8_t *game_file(const char *name, size_t *len) {
    void *obb = ffobb_open(edge_obb());
    uint8_t *b = obb ? ffobb_read(obb, name, len) : NULL;
    if (obb) ffobb_close(obb);
    return b;
}
static image cut(uint8_t *px, int W, int H, int x0, int y0, int w, int h, int mirror) {  /* a piece of it; px goes */
    image o = {NULL, w, h};
    if (px && x0 >= 0 && y0 >= 0 && w > 0 && h > 0 && x0 + w <= W && y0 + h <= H && (o.px = malloc((size_t)w * (size_t)h * 4)))
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) memcpy(o.px + ((size_t)y * (size_t)w + (size_t)x) * 4, px + ((size_t)(y0 + y) * (size_t)W + (size_t)(x0 + (mirror ? w - 1 - x : x))) * 4, 4);
    free(px);
    return o;
}
static image trim(image o) {  /* to what can be seen */
    int x0 = o.w, y0 = o.h, x1 = -1, y1 = -1;
    for (int y = 0; o.px && y < o.h; y++) for (int x = 0; x < o.w; x++) if (o.px[((size_t)y * (size_t)o.w + (size_t)x) * 4 + 3]) {
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        y1 = y;
    }
    if (x1 < 0) { free(o.px); return (image){0}; }
    return cut(o.px, o.w, o.h, x0, y0, x1 - x0 + 1, y1 - y0 + 1, 0);
}
static uint8_t *in_pixels(const char *name, int w, int h) {
    static const int none[2] = {-1, -1};
    char id[PXSET_ID];
    pixpack_now(pixpack_cat_of(name), id);
    return pixpack_example(name, PXS_SET, id, w, h, 0, 0, none, none);
}
static image picture_of(int r, int art) {
    const int pic = (int)num(r, BD_PICTURE, 2), colour = (int)num(r, BD_COLOUR, 1), person = (int)num(r, BD_PERSON, 1);
    char name[40], file[48];
    int w = 0, h = 0;
    if (pic >= 0x200) snprintf(name, sizeof name, "fldchr%d_%d", pic - 0x200, colour); else snprintf(name, sizeof name, "mon%d_%d", pic, colour);
    snprintf(file, sizeof file, "%s.dat", name);
    uint8_t *px = jobart_game_sheet(file, &w, &h);
    if (px && art == BST_PIXEL) { uint8_t *q = in_pixels(name, w, h); free(px); px = q; }
    if (!px) return (image){0};
    /* a person is drawn from a sheet of figures, 50 x 50 each: the first picture of its way to stand (btlanm_sp.dat, group 0, block person - 1) */
    if (pic >= 0x200) return trim(cut(px, w, h, 1, person == 6 ? 101 : 151, 48, 48, person != 1));
    return trim((image){px, w, h});
}
uint8_t *bst_picture(int e, int art, int *w, int *h) {
    const bd_entry *x = entry(e);
    const int r = shown(x);
    if (r < 0) return NULL;
    image o = picture_of(r, art);
    for (int i = 0; !o.px && i < x->nrec; i++) o = picture_of(g_book.of[x->rec + i], art);  /* (a copy of a boss can be an empty picture) */
    *w = o.w; *h = o.h;
    return o.px;
}
int bst_both(int e) {
    static int rec = -1, both;
    static unsigned key;
    const int r = shown(entry(e));
    if (r < 0) return 0;
    if (r == rec && key == pixpack_example_key()) return both;
    const image a = picture_of(r, BST_HD), b = picture_of(r, BST_PIXEL);
    both = a.px && b.px && (a.w != b.w || a.h != b.h || memcmp(a.px, b.px, (size_t)a.w * (size_t)a.h * 4));
    free(a.px); free(b.px);
    rec = r; key = pixpack_example_key();
    return both;
}
int bst_both_with(int e, int art, const uint8_t *px, int w, int h) {
    const int r = shown(entry(e));
    if (r < 0 || !px) return 0;
    const image b = picture_of(r, !art);
    const int both = b.px && (w != b.w || h != b.h || memcmp(px, b.px, (size_t)w * (size_t)h * 4));
    free(b.px);
    return both;
}
int bst_art(void) { char id[PXSET_ID]; return pixpack_now(PXC_MON, id) ? BST_PIXEL : BST_HD; }
int bst_ground_name(int e, char name[40]) {
    const bd_entry *x = entry(e);
    const bd_site *s;
    if (shown(x) < 0 || !place_at(x, 0, NULL, NULL, &s)) return 0;
    snprintf(name, 40, "btlbg%d_%d", s->bg[0], s->bg[1]);
    return 1;
}
uint8_t *bst_ground(int e, int art, int *w, int *h) { char name[40]; return bst_ground_name(e, name) ? bst_ground_read(name, art, w, h) : NULL; }
uint8_t *bst_ground_read(const char *name, int art, int *w, int *h) {  /* what a 640 x 384 view of the battle shows of it (wsaxis.h; lookpic.c scene_row) */
    char file[48];
    size_t len = 0;
    int pw = 0, ph = 0, n = 0, tw = 1, th = 1;
    snprintf(file, sizeof file, "%s.dat", name);
    uint8_t *f = game_file(file, &len), *px = NULL;
    const int plain = f && len > 4 && !memcmp(f, "INP", 3) && stbi_info_from_memory(f + 4, (int)len - 4, &pw, &ph, &n);
    if (plain && art == BST_HD) px = stbi_load_from_memory(f + 4, (int)len - 4, &pw, &ph, &n, 4);
    free(f);
    if (!plain) return NULL;
    image o = {0};
    if (art == BST_HD) {
        if (px) { uint8_t *own = malloc((size_t)pw * (size_t)ph * 4); if (own) memcpy(own, px, (size_t)pw * (size_t)ph * 4); stbi_image_free(px); o = pw >= 644 && ph >= 391 ? cut(own, pw, ph, 4, 7, 640, 384, 0) : (image){own, pw, ph}; }
    } else {
        while (tw < pw) tw *= 2;
        while (th < ph) th *= 2;
        if (!(px = in_pixels(name, tw, th))) return NULL;
        int iw = 0, ih = 0;
        if (pixpack_bg_layout(&iw, &ih) == PIXBG_OWN && iw > 0 && ih > 0) { const int cw = iw < 640 ? iw : 640, ch = ih < 384 ? ih : 384; o = cut(px, tw, th, (iw - cw) / 2, (ih - ch) / 2, cw, ch, 0); }
        else if (tw == PIXBG_W && th == PIXBG_H) o = cut(px, tw, th, (int)pixbg_col(0), (int)pixbg_row(0), 320, 192, 0);
        else free(px);
    }
    *w = o.w; *h = o.h;
    return o.px;
}

/* ---- the battle */
static int g_new[16], g_nnew, g_fight;
static bc_row g_row[BC_KINDS];  /* who has been there in this battle, and how many of them fell */
static int g_nrow;
static bc_row *row_of(int rec) {
    for (int i = 0; i < g_nrow; i++) if (g_row[i].rec == rec) return &g_row[i];
    if (g_nrow == BC_KINDS) return NULL;
    g_row[g_nrow] = (bc_row){.rec = rec, .entry = -1};
    return &g_row[g_nrow++];
}
static int tests_log(void) { static int on = -1; if (on < 0) { const char *t = getenv("FFD_BST_LOG"); on = t && *t == '1'; } return on; }  /* tests: who the battle names, when */
void bst_saw(int rec, int hidden, int drawn, int hp, int full) {
    if (tests_log() && (!g_fight || (hidden && drawn && !bs_bits(rec)))) rt_log("bestiary: %s: monster %d%s%s\n", g_fight ? "in the fight" : "at the start", rec, hidden ? ", a hidden row" : "", hidden && drawn ? ", drawn now" : "");
    if (hidden && !drawn) return;
    bc_row *w = row_of(rec);
    if (w) { w->hp = hp; w->full = full; }
    if (hidden && there() && rec > 0 && rec < g_book.nrec && g_book.entry_of[rec] >= 0) {  /* a copy the boss's script brings in: the one that stood there from the start stays the one to show */
        const bd_entry *x = &g_book.entry[g_book.entry_of[rec]];
        for (int i = 0; i < x->nrec; i++) if (g_book.of[x->rec + i] != rec && bs_bits(g_book.of[x->rec + i]) & BS_MET) return;
    }
    if (bs_note(rec, g_fight & 1 && bs_when(rec) ? 0 : BS_MET) && g_nnew < 16) g_new[g_nnew++] = rec;
}
void bst_beaten(int rec) {
    bc_row *w = row_of(rec);
    if (tests_log()) rt_log("bestiary: fallen: monster %d\n", rec);
    if (w) w->fell++;
}
void bst_ended(unsigned result, int formation) {
    const int book = there();
    for (int i = 0; i < g_nrow; i++) {
        const int r = g_row[i].rec, in = book && r > 0 && r < g_book.nrec;
        g_row[i].entry = in ? g_book.entry_of[r] : -1;
        g_row[i].boss = in && bd_boss(&g_book, r);
    }
    const int all = bc_battle(g_row, g_nrow, result, formation);
    if (tests_log()) rt_log("bestiary: the battle is over: fight %d, %s (%#x), %d new, %d count%s\n", formation, result & BC_LOST ? "lost" : result & BC_WON ? "won" : result & BC_FLED ? "fled" : "ended by its script", result, g_nnew, all, all ? ":" : "");
    for (int i = 0; i < g_nrow; i++) {
        if (tests_log()) rt_log("bestiary:   monster %d%s: fell %d, HP %d of %d, counts %d\n", g_row[i].rec, g_row[i].boss ? " (boss)" : "", g_row[i].fell, g_row[i].hp, g_row[i].full, g_row[i].add);
        if (!g_row[i].add) continue;
        int r = g_row[i].rec;
        bc_add(r, g_row[i].add);
        if (!(bs_bits(r) & BS_MET) && g_row[i].entry >= 0) {  /* (a boss's other form that was not noted as met itself: the one that was) */
            const bd_entry *x = &g_book.entry[g_row[i].entry];
            for (int k = 0; k < x->nrec; k++) if (bs_bits(g_book.of[x->rec + k]) & BS_MET) r = g_book.of[x->rec + k];
        }
        bs_note(r, BS_BEATEN);
    }
    g_nrow = g_fight = 0;
    keep();
}
void bst_battle(int moment) {
    int scen = -1, map = -1;
    if (moment == BST_BEGINS) { begin(); if (mapnow_where(&scen, &map)) bs_visit(scen, map); }
    g_fight = 1;
    if (moment != BST_BEGINS) return;
    if (tests_log()) rt_log("bestiary: the battle begins, map %d:%d, %d new\n", scen, map, g_nnew);
    keep();
}
void bst_tick(void) {
    static int seen;
    if (!g_fight) seen = 0;
    else if (rt_battle_look()) seen = 1;
    else if (seen) g_nrow = g_fight = seen = 0;  /* left without an end: back to the title. Nothing of it counts */
}
int bst_news(int *e, int max) {
    static int test = -1;  /* TEST FFD_BST_NEWS=n: the first n that were met are news, once */
    int n = 0;
    if (!there()) return 0;
    if (test < 0) { const char *t = test_getenv("FFD_BST_NEWS"); test = t ? atoi(t) : 0; }
    if (test) {
        for (int x = 0; x < g_book.nentry && n < test; x++) if (seen(&g_book.entry[x]) >= 0) { if (n < max) e[n] = x; n++; }
        test = 0;
        return n;
    }
    if (!g_nnew || g_fight) return 0;
    for (int i = 0; i < g_nnew; i++) {
        const int x = g_new[i] < g_book.nrec ? g_book.entry_of[g_new[i]] : -1;
        int old = x < 0;
        for (int k = 0; !old && k < g_book.entry[x].nrec; k++) {  /* its other form was met in an earlier battle, or came first in this one */
            const int r = g_book.of[g_book.entry[x].rec + k];
            int now = -1;
            for (int j = 0; j < g_nnew; j++) if (g_new[j] == r) now = j;
            old |= (bs_bits(r) & BS_MET && now < 0) || (now >= 0 && now < i);
        }
        if (old) continue;
        if (n < max) e[n] = x;
        n++;
    }
    g_nnew = 0;
    return n;
}

int bst_in_run(void) { return fj_lock_settings() != NULL; }
int bst_reset(void) {
    g_nnew = 0;
    for (int i = 0; i < g_nrow; i++) g_row[i].fell = 0;  /* (in the middle of a battle: what has fallen so far belongs to the old list, and is not kept) */
    return bs_reset() && bc_reset();
}
int bst_undo(void) { return bs_undo() && bc_undo(); }
int bst_can_undo(void) { return bs_aside() || bc_aside(); }
