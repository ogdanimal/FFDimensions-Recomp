/* See savelimit.h. */
#include "savelimit.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static fj_settings_t g_set;
static sl_state_t g_st;
static int g_run, (*g_keep)(sl_state_t *);

void sl_start(const fj_settings_t *s, const sl_state_t *st, int (*keep)(sl_state_t *)) {
    g_run = s != NULL;
    g_keep = keep;
    memset(&g_st, 0, sizeof g_st);
    if (!s) return;
    g_set = *s;
    fj_normal(&g_set);
    if (st) g_st = *st;
}
static int g_anywhere;
void sl_anywhere_set(int on) { g_anywhere = on != 0; }
int sl_anywhere(void) { return g_anywhere && !g_run; }
int sl_on(void) { return g_run && (g_set.saves || g_set.quicksave); }
static void keep(void) { if (g_keep) g_keep(&g_st); }  /* (not written: it still counts for as long as the program runs) */

int sl_saves_left_of(const fj_settings_t *s, const sl_state_t *st, int scn) {
    if (!s->saves) return -1;
    int max = (int)s->saves - 1, used = 0;
    if (s->savesper) for (int i = 0; i < 16; i++) used += st->saves[i];
    else used = scn >= 0 && scn < 16 ? st->saves[scn] : 0;
    return used < max ? max - used : 0;
}
int sl_saves_left(int scn) { return g_run ? sl_saves_left_of(&g_set, &g_st, scn) : -1; }
int sl_per_run(void) { return g_run && g_set.savesper; }
int sl_saves_used(void) {
    int n = 0;
    for (int i = 0; g_run && g_set.saves && i < 16; i++) n += g_st.saves[i];
    return n;
}
static int counts(int who) { return g_run && g_set.saves && who != SL_ENDING && !(who == SL_CHAPTER && !g_set.chapsave); }
int sl_may_save(int who, int scn) { return !counts(who) || sl_saves_left(scn) > 0; }
void sl_saved(int who, int scn) {
    if (!counts(who) || scn < 0 || scn > 15 || g_st.saves[scn] == 255) return;
    g_st.saves[scn]++;
    keep();
}

/* The game asks "save?" at the end of a chapter in one script on a map of its own, black and without the menu; the same in both versions (EVENTS.md: op 0x3b
 * YES_NO text 2, mask 1, line for No 2; 0x51 SAVE; 0x3f GOTO line 2). Scenario 12's stands before the last part; 14's come after the ending */
int sl_who(int mode, int scn, int map) {
    static const short end[][2] = {{2, 1201}, {3, 1401}, {4, 1201}, {6, 1301}, {7, 805}, {8, 1501}, {10, 1050}, {11, 2760}, {12, 9999}};
    if (scn == 14 && (map == 1401 || map == 1490)) return SL_ENDING;
    for (size_t i = 0; i < sizeof end / sizeof *end; i++) if (end[i][0] == scn && end[i][1] == map) return SL_CHAPTER;
    return mode == 5 ? SL_CHAPTER : SL_MENU;  /* 5: "to be continued", when the next chapter is not there */
}
int sl_script(uint8_t *op, int scn, int map) {
    if (op[0] != 0x3b || sl_who(0, scn, map) != SL_CHAPTER || sl_may_save(SL_CHAPTER, scn)) return 0;
    op[0] = 0x3f;
    op[1] = op[4];
    op[2] = op[5];
    return 1;
}

int sl_quick_left_of(const fj_settings_t *s, const sl_state_t *st) {
    if (!s->quicksave) return -1;
    const int max = (int)s->quicksave - 1;
    return st->quick < max ? max - st->quick : 0;
}
int sl_quick_left(void) { return g_run ? sl_quick_left_of(&g_set, &g_st) : -1; }
int sl_quick_max(void) { return !g_run || !g_set.quicksave ? -1 : (int)g_set.quicksave - 1; }
int sl_may_quick(void) { return !g_run || g_set.quicksave != 1; }
int sl_quick_new(void) {
    if (!g_run || g_set.quicksave < 2) return 0;  /* (no limit: nothing is counted) */
    const int had = g_st.quick;
    if (g_st.made < 0xffff) g_st.made++;  /* written each time: another window has to see that this is a new one */
    g_st.quick = 0;
    keep();
    return had;
}
void sl_merge(sl_state_t *m, const sl_state_t *f) {
    for (int i = 0; i < 16; i++) if (f->saves[i] > m->saves[i]) m->saves[i] = f->saves[i];
    if (f->made > m->made || (f->made == m->made && f->quick > m->quick)) { m->made = f->made; m->quick = f->quick; }
}
void sl_quick_back(int had) {
    if (!g_run || had <= g_st.quick) return;
    g_st.quick = (uint8_t)(had > 255 ? 255 : had);
    keep();
}
int sl_quick_load(void) {
    const int left = sl_quick_left();
    if (!left) return 0;
    if (left > 0) { g_st.quick++; keep(); }
    return 1;
}
int sl_over_ends(void) { return sl_on() && !g_set.gameover; }
int sl_restore_ok(void) { return !g_run || !g_set.restore; }

void sl_text(const sl_state_t *st, char *o, size_t n) {
    size_t l = 0;
    o[0] = 0;
    for (int i = 0; i < 16; i++) if (st->saves[i] && l < n) l += (size_t)snprintf(o + l, n - l, "%s%d:%d", l ? "," : "saves_used=", i, st->saves[i]);
    if (l && l < n) l += (size_t)snprintf(o + l, n - l, "\n");
    if (st->quick && l < n) l += (size_t)snprintf(o + l, n - l, "quick_used=%d\n", st->quick);
    if (st->made && l < n) snprintf(o + l, n - l, "quick_made=%d\n", st->made);
}
void sl_line(const char *key, const char *value, sl_state_t *st) {
    char *e;
    if (!strcmp(key, "quick_used")) {
        const long v = strtol(value, &e, 10);
        st->quick = e != value && !*e && v >= 0 ? (uint8_t)(v > 255 ? 255 : v) : 255;  /* not a number: all used, a changed file gives nothing */
    } else if (!strcmp(key, "quick_made")) {
        const long v = strtol(value, &e, 10);
        st->made = e != value && !*e && v >= 0 ? (uint16_t)(v > 0xffff ? 0xffff : v) : 0xffff;
    } else if (!strcmp(key, "saves_used")) {
        memset(st->saves, 0, sizeof st->saves);
        for (const char *q = value; *q; q += *q == ',') {
            const long i = strtol(q, &e, 10);
            if (e == q || *e != ':' || i < 0 || i > 15) goto bad;
            const char *w = e + 1;
            const long v = strtol(w, &e, 10);
            if (e == w || v < 0 || (*e && *e != ',')) goto bad;
            st->saves[i] = (uint8_t)(v > 255 ? 255 : v);
            q = e;
        }
        return;
bad:
        memset(st->saves, 255, sizeof st->saves);
    }
}

/* what is left, for the player */
int sl_left_text(const fj_settings_t *in, const sl_state_t *st, int scn, char *o, size_t n) {
    fj_settings_t s = *in;
    fj_normal(&s);
    int l = 0;
    o[0] = 0;
    if (s.saves > 1 && (s.savesper || scn >= 0)) {  /* (none left: the title's words, rifts_title.c) */
        const int k = sl_saves_left_of(&s, st, scn);
        l = k ? snprintf(o, n, "Saves left: %d%s.", k, s.savesper ? "" : " in this chapter") : snprintf(o, n, "No saves left in this %s.", s.savesper ? "run" : "chapter");
    }
    if (s.quicksave > 1 && l >= 0 && (size_t)l < n) {
        const int k = sl_quick_left_of(&s, st);
        if (k) snprintf(o + l, n - (size_t)l, "%sQuick Save loads left: %d.", l ? " " : "", k);
        else snprintf(o + l, n - (size_t)l, "%sNo Quick Save loads left.", l ? " " : "");
    }
    return o[0] != 0;
}
int sl_used_text(const fj_settings_t *in, const sl_state_t *st, int scn, char *o, size_t n) {
    fj_settings_t s = *in;
    fj_normal(&s);
    o[0] = 0;
    if (s.saves < 2) return 0;
    const int max = (int)s.saves - 1, one = !s.savesper && scn >= 0 && scn < 16;
    int used = 0;
    for (int i = 0; i < 16; i++) if (!one || i == scn) used += s.savesper || st->saves[i] < max ? st->saves[i] : max;  /* (a changed run.txt says 255) */
    if (s.savesper && used > max) used = max;
    if (one || s.savesper) snprintf(o, n, "%d of %d", used, max); else snprintf(o, n, "%d", used);
    return one ? 2 : 1;
}
int sl_menu_label(int id, int scn, const char *label, char *o, size_t n) {
    const int quick = id == 0x3b, left = quick ? sl_quick_left() : id == 0x3c ? sl_saves_left(scn) : -1;
    if (left < 0 || !label || (quick ? g_set.quicksave : g_set.saves) < 2) return 0;
    if (quick && !strcmp(label, "Quick Save")) snprintf(o, n, "%s (%d load%s)", label, left, left == 1 ? "" : "s");
    else snprintf(o, n, !strcmp(label, "Save") ? "%s (%d left)" : "%s (%d)", label, left);  /* (another language: the number alone) */
    return 1;
}
