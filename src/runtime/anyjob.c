/* Any job for either side (anyjob.h). The side of a hero (+0x32) and the learned jobs are changed for single calls of the game, never stored. */
#include "anyjob.h"
#include "jobwork.h"
#include "portraits.h"
#include "cui_eng.h"
#include "ff.h"  /* ff_eng_playtime */
#include "font.h"
#include "fourjob.h"
#include "mapnow.h"
#include <stdio.h>

#ifdef FFD_V113
enum { GC_MEMBERS = 0x19208, GC_PARTY = 0x2049c, GC_LEARNED = 0x2059c, GC_BANK_MAGIC = 0x2050c };
#else
enum { GC_MEMBERS = 0x1a180, GC_PARTY = 0x21424, GC_LEARNED = 0x21524, GC_BANK_MAGIC = 0x21494 };
#endif
/* GC_BANK_MAGIC: the magic "learned by everyone", 256 bits for each of the three item banks (GameClass::LearnMagicGlobal: 1.2.0 0x3ea924, 1.1.3 0xc92f4;
 * the bank in use is the int at GC_BANK_MAGIC + 0x29c). IsMagicLearn takes a member's own bit or the bit of the bank in use. */
enum { M_SIZE = 0x4c4, M_SIDE = 0x32, M_JOB = 0x34, M_EQUIP_LOCK = 0x58, M_MAGIC = 0x5c, M_CAN_CHANGE = 0xbc, M_LEVEL = 0x114, M_HP = 0x118, M_MP = 0x11c, M_HPMAX = 0x1f0, M_MPMAX = 0x1f4,
       HEROES = 8, JOBLESS = 1, LIST_MAX = 13 /* the page's grid 4 + 4 + 5; the menu has 14 picture slots, the hand's pointer comes right after them */ };

static int g_rule, g_view, g_ask, g_own_call;  /* g_view: 1 = the other side's list; g_own_call: this CreateJobList is ours, keep the view */
char anyjob_note[480];
int anyjob_note_menu;

int anyjob_mode(void) {
    const fj_settings_t *f = fj_lock_settings();
    if (f) return !f->cross ? AJ_OFF : f->nodraw == FJ_ANY_JOB || (f->nodraw && fj_jobs_count(f->jobs) >= LIST_MAX) ? AJ_TWO : AJ_ONE;  /* (one list holds 13: Jobless and twelve) */
    return g_rule ? AJ_TWO : AJ_OFF;
}
void anyjob_set(int on) {
    g_rule = on != 0;
#ifndef FFD_V113
    extern int g_fj_on;  /* the generated hooks run (fourjob_hook.c) */
    g_fj_on = fj_lock_on() || g_rule;
#endif
}
int anyjob_job_side(int job) { return job < 9 || job > 18 ? 0 : job & 1 ? 1 : 2; }
static int foreign(int side, int job) { int s = anyjob_job_side(job); return s && (side == 1 || side == 2) && !(s & side); }

static uint64_t game(void) { uint64_t a = cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)); return a ? cui_rd_ptr(a) : 0; }
static uint64_t member(uint64_t gc, int id) { return gc + GC_MEMBERS + (uint64_t)id * M_SIZE; }
static int party_id(uint64_t gc, int slot) {  /* as GetPartyMemberID; -1 = none */
    int p = cui_rd32(gc + GC_PARTY);
    return p < 0 || p > 2 || slot < 0 || slot > 7 ? -1 : cui_rd32(gc + GC_PARTY + 4 + 0x20u * (uint32_t)p + 4u * (uint32_t)slot);
}
static uint32_t side_jobs(int side) {
    uint32_t m = 0;
    for (int j = 9; j <= 18; j++) if (anyjob_job_side(j) == side) m |= 1u << j;
    return m;
}
static uint32_t learned(uint64_t gc) { return (uint32_t)(cui_rd8(gc + GC_LEARNED) | cui_rd8(gc + GC_LEARNED + 1) << 8 | cui_rd8(gc + GC_LEARNED + 2) << 16) & 0xfffffu; }

/* ---- the lists */
int anyjob_list(uint8_t b[3], const uint8_t *mem, uint8_t *side) {
    int own = mem[M_SIDE], job = mem[M_JOB], mode = anyjob_mode();
    if (mem[0x30] >= HEROES || (own != 1 && own != 2)) return 0;
    uint32_t top = (uint32_t)b[2] << 16 & 0xf00000u, v;
    *side = (uint8_t)own;
    if (mode == AJ_TWO) {
        if (!g_own_call) g_view = foreign(own, job);  /* the page opens on the list that holds the hero's job */
        const int own_choice = fj_lock_on() && fj_lock_settings()->nodraw == FJ_OWN_CHOICE;
        if (!g_view) return own_choice ? fj_lock_mask(b, mem) : 0;  /* else exactly the game's own list */
        if (own_choice) fj_lock_mask(b, mem);
        v = (b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16) & 0xfffffu;
        v &= side_jobs(3 - own) | 1u << JOBLESS | (job < 20 ? 1u << job : 0);
        *side = 3;
    } else {
        if (!fj_lock_mask(b, mem)) return 0;
        v = (b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16) & 0xfffffu;
        if (mode == AJ_ONE) *side = 3;
    }
    if (*side == 3) {  /* never more than the page holds */
        int n = 0;
        for (int j = 1; j < 20; j++) n += v >> j & 1;
        if (n > LIST_MAX) { rt_log("anyjob: %d jobs do not fit the list: the hero's own side only\n", n); *side = (uint8_t)own; }
    }
    v |= top;
    b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); b[2] = (uint8_t)(v >> 16);
    return 1;
}
int anyjob_menu_side(const uint8_t *mem) { return anyjob_mode() != AJ_OFF && mem[0x30] < HEROES && (mem[M_SIDE] == 1 || mem[M_SIDE] == 2); }

/* the Job page with its list up and a second list to show: the hero's id, else -1 */
static int page_hero(uint64_t gc) {
    if (anyjob_mode() != AJ_TWO || !gc || !cui_rd8(gc + cui_off(CUI_GAME_MENU)) || cui_rd8(gc + cui_off(CUI_GAME_4DEF0)) || cui_rd8(gc + cui_off(CUI_GAME_4E0C8))) return -1;
    uint64_t m = gc + cui_off(CUI_GAME_MENU);
    if (cui_rd32(m + cui_off(CUI_MENU_10)) != 1 || cui_rd32(m + cui_off(CUI_MENU_14)) != 1 || cui_rd32(m + cui_off(CUI_MENU_40)) != 1) return -1;
    int id = party_id(gc, cui_rd32(m + 0x38));
    if (id < 0 || id >= HEROES) return -1;
    uint64_t h = member(gc, id);
    int own = cui_rd8(h + M_SIDE);
    if (own != 1 && own != 2) return -1;
    return cui_rd8(h + M_CAN_CHANGE) & 1 && (g_view || learned(gc) & side_jobs(3 - own)) ? id : -1;
}
int anyjob_page(void) {
    uint64_t gc = game();
    int id = page_hero(gc);
    if (id < 0) return -1;
    int own = cui_rd8(member(gc, id) + M_SIDE);
    return g_view ? 3 - own : own;
}
void anyjob_ask(void) { g_ask = 1; }

/* ---- the details of a job with one button. JobFunc (1.2.0 0x3fcc5c, 1.1.3 0xd6738), step 1 = the list: confirm goes to step 2 and tries the job on (the numbers before /
 * after), Left / Right there turn +0x2c between these numbers and the details. Y = that confirm, and the switch is turned after the step, before the picture.
 * (Seen in Jorsall1's decompilation, menu_job.cpp) */
enum { J_CMD = 0x24, J_VIEW = 0x2c, J_LIST = 0x370, J_COUNT = 0x3c0, J_ROWS = 20, M_JOBLEVEL = 0xc4 };
#ifdef FFD_V113
enum { J_BEST = 0x6c0 };
#else
enum { J_BEST = 0x6c8 };
#endif
static int g_info_ask, g_info_open;
static int info_job(uint64_t m) {  /* the job under the hand */
    const int at = cui_rd32(m + cui_off(CUI_MENU_28)), n = cui_rd32(m + J_COUNT);
    return at >= 0 && at < n ? cui_rd32(m + J_LIST + 4u * (uint32_t)at) : -1;
}
int jobinfo_page(void) {
    const uint64_t gc = game(), m = gc ? gc + cui_off(CUI_GAME_MENU) : 0;
    if (!m || !cui_rd8(m) || cui_rd32(m + cui_off(CUI_MENU_10)) != 1 || cui_rd32(m + cui_off(CUI_MENU_14)) != 1) { g_info_open = 0; return 0; }
    const int step = cui_rd32(m + cui_off(CUI_MENU_40));
    if (step != 2) g_info_open = 0;  /* (Left / Right to the numbers and a message box over the page keep it: only the way back to the list ends it) */
    if (cui_rd8(gc + cui_off(CUI_GAME_4DEF0)) || cui_rd8(gc + cui_off(CUI_GAME_4E0C8))) return 0;
    if (g_info_open) return 2;
    if (step != 1 || cui_rd32(m + J_CMD) || info_job(m) < 2) return 0;  /* (Jobless has no details, "Max JLV up" asks a question) */
    const int id = party_id(gc, cui_rd32(m + 0x38));
    return id >= 0 && id < HEROES && cui_rd8(member(gc, id) + M_CAN_CHANGE) & 1;
}
void jobinfo_ask(void) {
    g_info_ask = 1;
#ifndef FFD_V113
    extern int g_fj_on;
    g_fj_on = 1;  /* the hook at JobFunc's entry; jobinfo_done sets it back */
#endif
}
int jobinfo_wanted(void) { return g_info_ask; }
void jobinfo_done(uint64_t m) {
    const uint64_t gc = game();
    g_info_ask = 0;
#ifndef FFD_V113
    extern int g_fj_on;
    g_fj_on = fj_lock_on() || g_rule;
#endif
    if (!gc || m != gc + cui_off(CUI_GAME_MENU) || cui_rd32(m + cui_off(CUI_MENU_10)) != 1 || cui_rd32(m + cui_off(CUI_MENU_40)) != 2) return;  /* (the game said no) */
    const int job = info_job(m);
    int best = 0;  /* the party's highest level in it: the abilities up to there have their names */
    if (job < 2 || job >= 20) return;
    for (int s = 0; s < 8; s++) {
        const int id = party_id(gc, s);
        if (id < 0 || id >= HEROES) continue;
        const int v = (int8_t)cui_rd8(member(gc, id) + M_JOBLEVEL + (uint64_t)job);
        if (v > best) best = v;
    }
    cui_wr32(m + J_BEST, best);
    cui_wr32(m + cui_off(CUI_MENU_BE4), 0);
    cui_wr32(m + cui_off(CUI_MENU_BE8), J_ROWS);
    cui_wr32(m + J_VIEW, 1);
    g_info_open = 1;
    rt_log("job details: job %d, best level %d\n", job, best);
}
int anyjob_switch(uint64_t menu) {
    if (!g_ask) return 0;
    g_ask = 0;
    uint64_t gc = game();
    int id = page_hero(gc);
    if (id < 0 || menu != gc + cui_off(CUI_GAME_MENU)) return 0;
    uint64_t a[2] = {menu, member(gc, id)}, se[2] = {gc + cui_off(CUI_GAME_SOUND), 1};
    g_view = !g_view;
    g_own_call = 1;
    cui_call(CUI_FN_CREATE_JOB_LIST, 2, a);  /* (its own hook asks anyjob_list) */
    g_own_call = 0;
    const int n = cui_rd32(menu + 0x3c0), at = cui_rd32(menu + 0x74);  /* + 0x74: the hero's current job in the list just made, 0 when it is not there */
    cui_wr32(menu + cui_off(CUI_MENU_28), portraits_rows_on() && at > 0 && at < n ? at : 0);  /* the hand on the first job, as the game does for the next hero; on the page around the portraits: on the hero's own */
    cui_call(CUI_FN_RESERVE_SE, 2, se);
    rt_log("anyjob: hero %d, the %s side's list, %d jobs\n", id, g_view ? "other" : "own", cui_rd32(menu + 0x3c0));
    return 1;
}
const char *anyjob_word(int side) {  /* host words, in the game's languages (as padui's wm_word) */
    static const char *w[][2] = {
        {"\u5149\u306e\u30b8\u30e7\u30d6", "\u95c7\u306e\u30b8\u30e7\u30d6"},  /* ja */
        {"Light jobs", "Dark jobs"},
        {"Jobs de Lumi\u00e8re", "Jobs des T\u00e9n\u00e8bres"},
        {"\u5149\u4e4b\u804c\u4e1a", "\u6697\u4e4b\u804c\u4e1a"},              /* zh-Hans */
        {"\u5149\u4e4b\u8077\u696d", "\u6697\u4e4b\u8077\u696d"},              /* zh-Hant */
        {"\ube5b\uc758 \uc7a1", "\uc5b4\ub460\uc758 \uc7a1"},                  /* ko */
        {"Trabajos de Luz", "Trabajos de Oscuridad"},
    };
    int l = font_language == 0 ? 0 : font_language == 2 ? 2 : font_language == 6 ? 3 : font_language == 7 ? 4 : font_language == 8 ? 5 : langpack_active() ? 6 : 1;
    return w[l][side == 2];
}

const char *anyjob_points_word(void) {  /* the Job page's way to our "Job points": the name the game's own texts have for them */
    const int l = font_language;
    return l == 0 ? "\u30b8\u30e7\u30d6\u30dd\u30a4\u30f3\u30c8" : l == 2 ? "Points de classe" : l == 6 ? "\u804c\u4e1a\u70b9\u6570" : l == 7 ? "\u8077\u696d\u9ede\u6578" : l == 8 ? "\uc7a1 \ud3ec\uc778\ud2b8"
           : langpack_active() ? "Puntos de trabajo" : "Job points";
}

/* ---- "Order of the jobs": a gift also teaches the first skills of the job that normally comes there. In another order whoever is in such a job has
 * them (the job was given, or nobody could be in it). Barlight, Endark, Meteor stay the story's presents at their place */
static void order_skills(uint64_t gc) {
    static const struct { uint8_t job, magic; } k[] = {{9, 101}, {10, 147}, {11, 117}, {12, 95}, {14, 127}, {15, 220}, {16, 67}, {16, 68}, {16, 69}};
    for (int h = 0; h < HEROES; h++) {
        uint64_t m = member(gc, h);
        const int job = cui_rd8(m + M_JOB);
        for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++) {
            const uint64_t at = m + M_MAGIC + (k[i].magic >> 3);
            const uint8_t bit = (uint8_t)(1u << (k[i].magic & 7));
            if (k[i].job != job || cui_rd8(at) & bit) continue;
            cui_wr8(at, cui_rd8(at) | bit);
            rt_log("anyjob: hero %d (job %d) has skill %d, the job came in another order\n", h, job, k[i].magic);
        }
    }
}

/* ---- the skills the story gives by name, to one side's heroes only (spec 3.3): a hero of the other side in that job has them as soon as one of the
 * job's own side has them; never earlier, never taken away.
 * 0.9.3 (reported by Ayz to Jorsall1, whose 1.0.4 fixes the same in his cheat): the first skill of the Dragoon (Fire Breath 101), the Bard (Lovely
 * Lullaby 117) and the Dark Knight (Darkness 95) is not given to heroes at all: the gift puts it into the set of the item bank in use ("learned by
 * everyone", GC_BANK_MAGIC), which is the job's own side's. A hero of the other side, played with the other bank, never had it. So "the job's own side
 * has it" also means: a bank's set has it. Barlight 240 (Seer) and Endark 250 (Magus) are given to the own side's heroes like the others; they were
 * left out as "no job's skill", but the abilities Res. Element and Boost Element list them. */
static int bank_has(uint64_t gc, int magic) {
    for (unsigned b = 0; b < 3; b++) if (cui_rd8(gc + GC_BANK_MAGIC + 0x20u * b + (unsigned)(magic >> 3)) & (1u << (magic & 7))) return 1;
    return 0;
}
void anyjob_skills(void) {
    static const struct { uint8_t job, magic; } k[] = {{9, 101}, {10, 147}, {11, 117}, {12, 95}, {14, 127}, {14, 136}, {15, 220}, {16, 67}, {16, 68}, {16, 69},
                                                       {17, 23}, {17, 240}, {18, 47}, {18, 250}};
    uint64_t gc = game();
    if (!gc) return;
    if (fj_lock_on() && fj_lock_settings()->order) order_skills(gc);
    if (anyjob_mode() == AJ_OFF) return;
    for (int h = 0; h < HEROES; h++) {
        uint64_t m = member(gc, h);
        int job = cui_rd8(m + M_JOB);
        if (!foreign(cui_rd8(m + M_SIDE), job)) continue;
        for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++) {
            uint64_t at = M_MAGIC + (k[i].magic >> 3);
            uint8_t bit = (uint8_t)(1u << (k[i].magic & 7));
            if (k[i].job != job || cui_rd8(m + at) & bit) continue;
            int o = 0;
            while (o < HEROES && !(cui_rd8(member(gc, o) + M_SIDE) == anyjob_job_side(job) && cui_rd8(member(gc, o) + at) & bit)) o++;
            if (o == HEROES && !bank_has(gc, k[i].magic)) continue;
            cui_wr8(m + at, cui_rd8(m + at) | bit);
            if (o < HEROES) rt_log("anyjob: hero %d (job %d) has skill %d, as hero %d\n", h, job, k[i].magic, o);
            else rt_log("anyjob: hero %d (job %d) has skill %d, as the job's own side (a bank's set)\n", h, job, k[i].magic);
        }
    }
}

/* ---- switched off, normal game (spec 3.4): the current party's heroes in a job of the other side become Jobless. The others keep it until their party
 * is played: the equipment goes into the bag in use, which is their own side's only then. */
static void jobless(uint64_t gc) {
    static uint8_t told;  /* heroes whose full bag was reported */
    char done[160] = "", full[160] = "";
    int n = 0;
    for (int s = 0; s < 8; s++) {
        int id = party_id(gc, s);
        if (id < 0) continue;  /* an empty place */
        if (id >= HEROES) continue;
        uint64_t m = member(gc, id), t[2] = {gc + cui_off(CUI_GAME_MENU), (uint64_t)id}, a[3] = {gc, m, JOBLESS};
        int job = cui_rd8(m + M_JOB);
        if (!foreign(cui_rd8(m + M_SIDE), job)) { told &= (uint8_t)~(1u << id); continue; }
        if (cui_rd32(m + M_EQUIP_LOCK) & 0x1f) continue;  /* the story has locked the equipment */
        char name[32];
        snprintf(name, sizeof name, "%.30s", cui_cstr(m));
        if (!(cui_call(CUI_FN_EQUIP_FITS_BAG, 2, t) & 0xff)) {  /* the game's own check; ChangeJob would cut at 99 without a word */
            if (!(told & 1u << id)) snprintf(full + strlen(full), sizeof full - strlen(full), "%s%s", full[0] ? ", " : "", name);
            told |= (uint8_t)(1u << id);
            continue;
        }
        cui_call(CUI_FN_CHANGE_JOB, 3, a);
        for (int i = 0; i < 2; i++) {
            uint64_t cur = m + (i ? M_MP : M_HP), max = m + (i ? M_MPMAX : M_HPMAX);
            if (cui_rd32(cur) > cui_rd32(max)) cui_wr32(cur, cui_rd32(max));
        }
        told &= (uint8_t)~(1u << id);
        rt_log("anyjob: off: hero %d is Jobless now (was job %d)\n", id, job);
        snprintf(done + strlen(done), sizeof done - strlen(done), "%s%s", done[0] ? ", " : "", name);
        n++;
    }
    if (n) snprintf(anyjob_note, sizeof anyjob_note, n == 1 ? "%s is Jobless now: that job belongs to the other side." : "Jobless now: %s. Their jobs belong to the other side.", done);
    else if (full[0]) snprintf(anyjob_note, sizeof anyjob_note, "%s: job kept for now. The bag has no room for the equipment.", full);
}
/* ---- the party rules of a run (fj_party): looked at whenever the field is idle, so after the Job page, a change of the row, a load or the merge of the
 * sides alike. Only the heroes in slots 0 to 4 count: they fight. Nothing is changed, the player is told */
enum { FINAL_PART = 11 };  /* the scenario */
static int fighters(uint64_t gc, fj_hero_t h[5]) {
    int n = 0;
    for (int s = 0; s < 5; s++) {
        int id = party_id(gc, s);
        if (id < 0) continue;  /* an empty place */
        if (id >= HEROES) continue;
        uint64_t m = member(gc, id);
        h[n++] = (fj_hero_t){(uint8_t)id, cui_rd8(m + M_SIDE) & 2 ? FJ_DARK : FJ_LIGHT, (uint8_t)cui_rd8(m + M_JOB)};
    }
    return n;
}
static const char *job_names(const folly_state_t *st, uint32_t jobs, const char *last, char *o, size_t n) {  /* last = before the last one */
    o[0] = 0;
    for (int j = 1; j < 20; j++) if (jobs >> j & 1) snprintf(o + strlen(o), n - strlen(o), "%s%s", !o[0] ? "" : jobs >> j == 1 ? last : ", ", st->jobname[j]);
    return o;
}
void anyjob_rule_text(folly_state_t *st) {  /* st: names and learned jobs are there */
    const fj_settings_t *f = fj_lock_settings();
    const fj_draw_t *d = fj_lock_draw();
    uint64_t gc = game();
    fj_hero_t h[5];
    fj_party_t p;
    char t[160];
    st->rule[0][0] = st->rule[1][0] = 0;
    if (!f || !gc || (f->rule == FJ_RULE_ANY && !f->forbidden && !f->last)) return;
    const int n = fighters(gc, h);
    fj_party(f, d, st->learned, fj_lock_state(), h, n, &p);
    uint32_t to = 0;
    int same = 1;
    for (int i = 0; i < n; i++) {
        if (!(p.wrong >> h[i].hero & 1)) continue;
        uint32_t m = fj_rule_jobs(f, d, h[i].side, h[i].hero, st->learned, fj_lock_state());
        if (to && m != to) same = 0;
        to = m;
    }
    char *o = st->rule[0];
    const size_t z = sizeof st->rule[0];
    for (int i = 0; i < n; i++) {
        if (!(p.wrong >> h[i].hero & 1)) continue;
        uint32_t m = fj_rule_jobs(f, d, h[i].side, h[i].hero, st->learned, fj_lock_state());
        snprintf(o + strlen(o), z - strlen(o), "%s%s", !o[0] ? "Change jobs: " : same ? ", " : "; ", st->hero[h[i].hero]);
        if (!same) snprintf(o + strlen(o), z - strlen(o), " to %s", job_names(st, m, " or ", t, sizeof t));
    }
    if (o[0]) snprintf(o + strlen(o), z - strlen(o), same ? " to %s." : ".", job_names(st, to, " or ", t, sizeof t));
    if (p.free) snprintf(st->rule[1], sizeof st->rule[1], "Take different jobs. Free: %s.", job_names(st, p.free, ", ", t, sizeof t));
}
#ifdef FFD_V113
enum { GC_SCENE = 0x166dc, GC_FLAG5 = 0x191fc };
#else
enum { GC_SCENE = 0x175f8, GC_FLAG5 = 0x1a174 };
#endif
int anyjob_run_now(run_now_t *o) {
    const uint64_t gc = game();
    fj_hero_t h[5];
    int64_t ms = 0;
    memset(o, 0, sizeof *o);
    if (!gc || (cui_rd32(gc + GC_SCENE) != 3 && cui_rd32(gc + GC_SCENE) != 4)) return 0;
    o->in_game = 1;
    o->ended = cui_rd32(gc + GC_FLAG5) >> 12 & 1;
    o->scenario = cui_rd32(gc + cui_off(CUI_GAME_19FE0));
    if (ff_eng_playtime(&ms) && ms > 0) o->play = (int)(ms / 1000);
    o->nfight = fighters(gc, h);
    for (int i = 0; i < o->nfight; i++) o->fight[i] = h[i].hero;
    for (int id = 0; id < HEROES; id++) {
        o->job[id] = (uint8_t)cui_rd8(member(gc, id) + M_JOB);
        o->level[id] = (uint8_t)(cui_rd8(member(gc, id) + M_LEVEL) + 1);  /* (kept as the last level's number: LV 255 = 254) */
    }
    return 1;
}
static void rules(uint64_t gc) {
    static struct { fj_hero_t h[5]; int n; uint32_t learned, state; } seen, now;
    static struct { fj_party_t p; int choose; } last;
    const fj_settings_t *f = fj_lock_settings();
    fj_party_t p;
    if (!f || f->nodraw == FJ_ANY_JOB) return;
    if (f->forbidden && !fj_lock_final() && cui_rd32(gc + cui_off(CUI_GAME_19FE0)) >= FINAL_PART) fj_lock_reached_final();
    fj_lock_joined_set(cui_rd32(gc + cui_off(CUI_GAME_FIELD) + cui_off(CUI_FIELD_E598)) >> 23 & 1);
    memset(&now, 0, sizeof now);
    now.n = fighters(gc, now.h); now.learned = learned(gc); now.state = fj_lock_state();
    if (!now.n || !memcmp(&now, &seen, sizeof now)) return;  /* (none: a scene with a guest alone) */
    seen = now;
    if (f->rule == FJ_RULE_ANY && !f->forbidden && !f->last) return;
    const int choose = fj_lock_must_choose();
    fj_party(f, fj_lock_draw(), now.learned, now.state, now.h, now.n, &p);
    if (!memcmp(&p, &last.p, sizeof p) && choose == last.choose) return;
    last.p = p; last.choose = choose;
    static folly_state_t st;
#ifdef FFD_V113
    if (!fourjob113_state(&st)) return;
#else
    if (!rt_fourjob_state(&st)) return;
#endif
    if (choose) snprintf(anyjob_note, sizeof anyjob_note, "Light and Dark fight together now. Choose your five jobs: Settings, Game, Dimensional Rifts.");
    else if (st.rule[0][0] || st.rule[1][0]) snprintf(anyjob_note, sizeof anyjob_note, "%s%s%s", st.rule[0], st.rule[0][0] && st.rule[1][0] ? " " : "", st.rule[1]);
    else snprintf(anyjob_note, sizeof anyjob_note, "-");  /* put right: a line still up goes */
}
void anyjob_frame(void) {
    static int asked;  /* a request the page did not take in two ticks is dropped */
    asked = g_ask ? asked + 1 : 0;
    if (asked > 2) g_ask = asked = 0;
    uint64_t gc = game();
    jobwork_frame();
    jobinfo_page();  /* every tick, also without a button: back on the list ends a page opened with Y, before a finger can open the next one */
    if (!gc || !mapnow_quiet()) return;  /* (never while a talk or a scene runs: it may hold heroes and equipment) */
    anyjob_skills();
    if (anyjob_mode() == AJ_OFF && !fj_lock_on()) jobless(gc);
    rules(gc);
}
