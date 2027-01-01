/* jobwork.h */
#include "jobwork.h"
#include "anyjob.h"
#include "cui_eng.h"
#include "edgeload.h"
#include "jobgifts.h"
#include "mapnow.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void rt_log(const char *fmt, ...);
void rt_enhance_recompute(void);

#ifdef FFD_V113
enum { GC_MEMBERS = 0x19208, GC_PARTY = 0x2049c, GC_ABILITIES = 0x2056c, GC_MAGIC = 0x2050c, GC_BANK = 0x207a8, GC_LEARNED = 0x2059c, GC_JOBS = 0x4888c, JOB_SIZE = 0x8c, REC = 8,
       GC_ABILREC = 0x32024, ABIL_SIZE = 0x24, GC_SPELLREC = 0x31ff8, SPELL_SIZE = 0x50 };
#else
enum { GC_MEMBERS = 0x1a180, GC_PARTY = 0x21424, GC_ABILITIES = 0x214f4, GC_MAGIC = 0x21494, GC_BANK = 0x21730, GC_LEARNED = 0x21524, GC_JOBS = 0x4ddd0, JOB_SIZE = 0x98, REC = 0,
       GC_ABILREC = 0x34410, ABIL_SIZE = 0x30, GC_SPELLREC = 0x343c0, SPELL_SIZE = 0x58 };
#endif
/* a hero's record, the same in both. A job's and an ability's record begins with two pointers: from there on 1.1.3 is 8 bytes (REC) ahead */
enum { M_SIZE = 0x4c4, M_SIDE = 0x32, M_JOB = 0x34, M_ITEMS = 0x4e, M_LOCK = 0x58, M_MAGIC = 0x5c, M_ABILITY = 0x9c, M_JOBS = 0xbc, M_POINTS = 0xc0, M_LEVEL = 0xc4, M_REACH = 0xd8, M_AP = 0xec,
       M_HP = 0x118, M_MP = 0x11c, M_HPMAX = 0x1f0, M_MPMAX = 0x1f4, M_NSLOT = 0x302, M_SLOT = 0x304, SLOTS = 6, HEROES = 8, FREELANCER = 1 };
enum { J_SIDE = 0x10 - REC, J_SLOTS = 0x24 - REC, J_KIND = 0x54 - REC, J_GIVES = 0x68 - REC, J_FLAGS = 0x91 - REC, A_SIZE = 0x10 - REC, A_EQUIP = 0x22 - REC, GIVES_SLOT = 3 };

static struct { int story, free; uint64_t seed; uint8_t top[JP_JOBS]; int tops; } g_rule = {.free = JP_FREE};
static int g_title;  /* the heroes in memory are the title's, for the next new game: nobody has played them, no save was read into them */
static void write_free(int again);
void jobwork_set(int story, uint64_t seed, int free_levels, const uint8_t *top) {
    const int was = g_rule.free, tops = g_rule.tops;
    g_rule.story = story; g_rule.seed = seed;
    g_rule.free = free_levels < 0 || free_levels > JP_TOP ? JP_FREE : free_levels;
    g_rule.tops = top != NULL;
    if (top) memcpy(g_rule.top, top, sizeof g_rule.top);
    if (g_title && (g_rule.free != was || g_rule.tops != tops)) write_free(1);  /* the title wrote them when it came up; "New Game" only starts the first map */
#ifndef FFD_V113
    rt_enhance_recompute();  /* the message's hook runs only while something needs it (1.1.3: always) */
#endif
}
int jobwork_story_on(void) { return g_rule.story != JP_STORY_STANDARD; }
const uint8_t *jobwork_tops(void) { return g_rule.tops ? g_rule.top : NULL; }

static uint64_t game(void) { uint64_t a = cui_rd_ptr(cui_img(CUI_IMG_MYAPPLET)); return a ? cui_rd_ptr(a) : 0; }
static uint64_t member(uint64_t gc, int id) { return gc + GC_MEMBERS + (uint64_t)id * M_SIZE; }
static uint64_t job_rec(uint64_t gc, int job) { uint64_t t = cui_rd_ptr(gc + GC_JOBS); return t ? t + (uint64_t)job * JOB_SIZE : 0; }
static void wr16(uint64_t a, int v) { cui_wr8(a, (uint8_t)v); cui_wr8(a + 1, (uint8_t)(v >> 8)); }
static int bit_of(uint64_t set, int id) { return cui_rd8(set + (uint64_t)(id >> 3)) >> (id & 7) & 1; }

/* the player's own event files, read when something first asks (2 ms) */
static const jg_story *story(void) {
    static jg_story s;
    static int done;
    if (!done) {
        done = 1;
        void *obb = ffobb_open(edge_obb());
        const int r = obb ? jg_load(ffobb_read, obb, &s) : -1;
        if (obb) ffobb_close(obb);
        rt_log("job points: the story has %d and %d gifts%s\n", s.side[0].n, s.side[1].n, r ? " (its files can't be read)" : jg_even(&s) ? "" : " (the sides differ: Half and Shuffled leave them alone)");
    }
    return &s;
}

static struct { int forget, state; jp_edit e; } g_wish[HEROES];  /* the game stands still behind the settings: what is chosen there waits here */

int jobwork_heroes(uint8_t id[8]) {
    const uint64_t gc = game();
    int n = 0;
    const int p = gc ? cui_rd32(gc + GC_PARTY) : -1;
    for (int s = 0; s < 8 && p >= 0 && p <= 2; s++) {
        const int h = cui_rd32(gc + GC_PARTY + 4 + 0x20u * (uint32_t)p + 4u * (uint32_t)s);
        if (h < 0) continue;  /* an empty place: the others stand after it (the game looks at all eight too, GetPartyMemberID) */
        if (h < HEROES && cui_rd8(member(gc, h) + M_JOBS) & 1) id[n++] = (uint8_t)h;
    }
    return n;
}
static void read_hero(uint64_t m, jp_hero *h) {
    h->points = cui_rd32(m + M_POINTS);
    for (int j = 0; j < JP_JOBS; j++) {
        h->level[j] = cui_rd8(m + M_LEVEL + (uint64_t)j);
        h->reach[j] = cui_rd8(m + M_REACH + (uint64_t)j);
        h->ap[j] = cui_rd16(m + M_AP + 2 * (uint64_t)j);
    }
}
int jobwork_read(int hero, jp_hero *h, uint32_t *jobs) {
    const uint64_t gc = game(), m = gc ? member(gc, hero) : 0;
    memset(h, 0, sizeof *h);
    *jobs = 0;
    if (!gc || hero < 0 || hero >= HEROES || !job_rec(gc, 0) || !(cui_rd8(m + M_JOBS) & 1)) return 0;
    if (g_wish[hero].state == JW_WAITING) *h = g_wish[hero].e.now;
    else read_hero(m, h);
    const int side = anyjob_mode() == AJ_OFF ? cui_rd8(m + M_SIDE) : 3;
    for (int j = JP_FIRST; j <= JP_LAST; j++) {
        const uint64_t r = job_rec(gc, j);
        if (bit_of(gc + GC_LEARNED, j) && cui_rd8(r + J_SIDE) & side && cui_rd8(r + J_FLAGS) & 1) *jobs |= 1u << j;
    }
    return 1;
}

/* ---- what goes with a level */
static int gives(uint64_t gc, int job, int level, int *id) {  /* the reward for reaching `level` (1 .. 20): its kind, 0 = none */
    const uint64_t r = job_rec(gc, job);
    *id = cui_rd16(r + J_GIVES + 2 * (uint64_t)(level - 1));
    return cui_rd8(r + J_KIND + (uint64_t)(level - 1));
}
/* does another level the hero keeps give it too? (Only where a run has moved the abilities) */
static int still_given(uint64_t gc, const jp_hero *now, int kind, int id) {
    for (int j = JP_FIRST; j <= JP_LAST; j++)
        for (int l = 1; l <= now->level[j] && l <= JP_TOP; l++) { int v; if (gives(gc, j, l, &v) == kind && v == id) return 1; }
    return 0;
}
static int lost(uint64_t gc, int hero, const jp_edit *e, jw_skill *o, int max) {
    const uint64_t m = member(gc, hero);
    uint8_t had[2][32] = {{0}};  /* two jobs may teach the same */
    int n = 0;
    for (int j = JP_FIRST; j <= JP_LAST; j++)
        for (int l = e->now.level[j] + 1; l <= e->was.level[j] && l <= JP_TOP; l++) {
            int id;
            const int kind = gives(gc, j, l, &id);
            if ((kind != JG_ABILITY || id > 0x7f) && (kind != JG_SPELL || id > 0xff)) continue;
            if (!bit_of(m + (kind == JG_ABILITY ? M_ABILITY : M_MAGIC), id)) continue;
            if (jg_keeps(story(), hero, kind, id) || still_given(gc, &e->now, kind, id)) continue;
            uint8_t *const h = &had[kind == JG_SPELL][id >> 3];
            if (*h >> (id & 7) & 1) continue;
            *h |= (uint8_t)(1u << (id & 7));
            if (n < max) o[n] = (jw_skill){(uint8_t)kind, (uint8_t)j, (uint16_t)id};
            n++;
        }
    return n;
}
int jobwork_lost(int hero, const jp_edit *e, jw_skill *o, int max) {
    const uint64_t gc = game();
    return gc && hero >= 0 && hero < HEROES && job_rec(gc, 0) ? lost(gc, hero, e, o, max) : 0;
}
const char *jobwork_name(int kind, int id) {  /* GetPassiveAbilityData 0x3e245c / 0xc33e4, GetMgcData 0x3e27c8 / 0xc3658: a record begins with its name */
    const uint64_t gc = game(), t = gc ? cui_rd_ptr(gc + (kind == JG_SPELL ? GC_SPELLREC : GC_ABILREC)) : 0;
    const uint64_t s = t ? cui_rd_ptr(t + (uint64_t)id * (kind == JG_SPELL ? SPELL_SIZE : ABIL_SIZE)) : 0;
    return s ? cui_cstr(s) : "";
}
static int slots(uint64_t gc, int job, const jp_hero *h) {  /* as SetJobStatus counts them */
    const uint64_t r = job_rec(gc, job);
    int n = cui_rd8(r + J_SLOTS);
    if (job == FREELANCER && h->level[FREELANCER] >= JP_TOP) n += 2;
    if (cui_rd8(r + J_FLAGS) & 1)
        for (int l = 1, id; l <= h->level[job] && l <= JP_TOP; l++) if (gives(gc, job, l, &id) == GIVES_SLOT && id == 1 && n <= 5) n++;
    return n;
}
int jobwork_slots_lost(int hero, const jp_edit *e) {
    const uint64_t gc = game();
    if (!gc || hero < 0 || hero >= HEROES || !job_rec(gc, 0)) return 0;
    const int job = cui_rd8(member(gc, hero) + M_JOB);
    return job < JP_JOBS ? slots(gc, job, &e->was) - slots(gc, job, &e->now) : 0;
}

/* ---- Done */
enum { MOST = 160 };  /* skills: the job table has 155 */
void jobwork_apply(int hero, const jp_edit *e, int forget) {
    if (hero < 0 || hero >= HEROES) return;
    const jp_hero first = g_wish[hero].e.was;
    const int again = g_wish[hero].state == JW_WAITING;  /* the page read what is waited for (jobwork_read): the way there is one, from what the hero really has */
    g_wish[hero].forget = forget || (again && g_wish[hero].forget);  /* (extra points after a Done that forgets: it still does) */
    g_wish[hero].e = *e; g_wish[hero].state = JW_WAITING;
    if (again) g_wish[hero].e.was = first;
}
int jobwork_state(int hero) { return hero < 0 || hero >= HEROES ? JW_NONE : g_wish[hero].state; }

static int as_seen(const jp_hero *a, const jp_hero *b) {
    return a->points == b->points && !memcmp(a->level, b->level, sizeof a->level) && !memcmp(a->reach, b->reach, sizeof a->reach) && !memcmp(a->ap, b->ap, sizeof a->ap);
}
/* the abilities the hero has set: out go those whose slot is gone and those that are forgotten. (A slot holds an ability's id; the further slots of a long one a number
 * below 0.) 1 = one of them lets the hero wear something: as the game does then, all equipment goes into the bag */
static int set_out(uint64_t gc, int hero, const jp_edit *e, const jw_skill *gone, int ngone, int drop[SLOTS], int *ndrop) {
    const uint64_t m = member(gc, hero);
    const int job = cui_rd8(m + M_JOB), had = slots(gc, job, &e->was), own = (int16_t)cui_rd16(m + M_NSLOT);
    int nslot = slots(gc, job, &e->now), equip = 0;
    if (had != own) rt_log("job points: hero %d has %d ability slots, not the %d of the job's table: none is emptied\n", hero, own, had);
    if (had != own || nslot >= had) nslot = SLOTS;  /* only a slot that really goes takes its ability along */
    *ndrop = 0;
    for (int s = 0; s < SLOTS; s++) {
        drop[s] = 0;
        const int id = (int16_t)cui_rd16(m + M_SLOT + 2 * (uint64_t)s);
        if (id < 1) continue;
        const uint64_t t = cui_rd_ptr(gc + GC_ABILREC), r = t + (uint64_t)id * ABIL_SIZE;  /* GetPassiveAbilityData */
        if (!t) continue;
        int out = s + (cui_rd8(r + A_SIZE) ? cui_rd8(r + A_SIZE) : 1) > nslot;
        for (int i = 0; i < ngone && !out; i++) out = gone[i].kind == JG_ABILITY && gone[i].id == id && !(id < 0x80 && bit_of(gc + GC_ABILITIES + 16u * (uint32_t)cui_rd32(gc + GC_BANK), id));
        if (!out) continue;
        drop[s] = 1; ++*ndrop;
        if (cui_rd8(r + A_EQUIP) & 7) equip = 1;
    }
    return equip;
}
/* what the change really starts from: the page read what is waited for (jobwork_read) */
static jp_edit whole(int hero, const jp_edit *e) { jp_edit w = *e; if (g_wish[hero].state == JW_WAITING) w.was = g_wish[hero].e.was; return w; }
int jobwork_undresses(int hero, const jp_edit *e, int forget) {
    static jw_skill gone[MOST];
    const uint64_t gc = game(), m = gc ? member(gc, hero) : 0;
    if (!gc || hero < 0 || hero >= HEROES || !job_rec(gc, 0) || cui_rd8(m + M_JOB) >= JP_JOBS) return 0;
    int drop[SLOTS], n, worn = 0;
    for (int i = 0; i < 5; i++) worn |= (int16_t)cui_rd16(m + M_ITEMS + 2 * (uint64_t)i) > 0;
    if (!worn) return 0;
    const jp_edit w = whole(hero, e);
    const int ngone = forget || (g_wish[hero].state == JW_WAITING && g_wish[hero].forget) ? lost(gc, hero, &w, gone, MOST) : 0;
    return set_out(gc, hero, &w, gone, ngone > MOST ? MOST : ngone, drop, &n);
}
static int carry_out(uint64_t gc, int hero) {
    const jp_edit *e = &g_wish[hero].e;
    const uint64_t m = member(gc, hero);
    const int job = cui_rd8(m + M_JOB);
    jw_skill gone[MOST];
    jp_hero h;
    read_hero(m, &h);
    if (!(cui_rd8(m + M_JOBS) & 1) || job >= JP_JOBS || !as_seen(&h, &e->was)) return JW_CHANGED;
    const int ngone = g_wish[hero].forget ? lost(gc, hero, e, gone, MOST) : 0;
    if (ngone > MOST) return JW_CHANGED;
    int drop[SLOTS], ndrop;
    const int equip = set_out(gc, hero, e, gone, ngone, drop, &ndrop);
    if (equip) {
        const uint64_t t[2] = {gc + cui_off(CUI_GAME_MENU), (uint64_t)hero};
        if (cui_rd32(m + M_LOCK) & 0x1f) return JW_LOCKED;
        if (!(cui_call(CUI_FN_EQUIP_FITS_BAG, 2, t) & 0xff)) return JW_BAG;
    }
    /* from here on nothing can fail */
    cui_wr32(m + M_POINTS, e->now.points);
    cui_wr8(m + M_REACH, e->now.reach[0]);
    for (int j = JP_FIRST; j <= JP_LAST; j++) {
        cui_wr8(m + M_LEVEL + (uint64_t)j, e->now.level[j]);
        cui_wr8(m + M_REACH + (uint64_t)j, e->now.reach[j]);
        wr16(m + M_AP + 2 * (uint64_t)j, e->now.ap[j]);
    }
    for (int i = 0; i < ngone; i++) {
        const uint64_t at = m + (gone[i].kind == JG_ABILITY ? M_ABILITY : M_MAGIC) + (uint64_t)(gone[i].id >> 3);
        cui_wr8(at, (uint8_t)(cui_rd8(at) & ~(1u << (gone[i].id & 7))));
    }
    for (int s = 0; s < SLOTS; s++) {
        if (!drop[s]) continue;
        wr16(m + M_SLOT + 2 * (uint64_t)s, 0);
        for (int k = s + 1; k < SLOTS && (int16_t)cui_rd16(m + M_SLOT + 2 * (uint64_t)k) < 0; k++) wr16(m + M_SLOT + 2 * (uint64_t)k, 0);
    }
    if (equip) {
        /* the game's own change to the same job: equipment into the bag. It empties every ability slot: what stays is set again */
        int keep[SLOTS];
        for (int s = 0; s < SLOTS; s++) keep[s] = cui_rd16(m + M_SLOT + 2 * (uint64_t)s);
        const uint64_t a[3] = {gc, m, (uint64_t)job};
        cui_call(CUI_FN_CHANGE_JOB, 3, a);
        for (int s = 0; s < SLOTS; s++) wr16(m + M_SLOT + 2 * (uint64_t)s, keep[s]);
    }
    const uint64_t a[3] = {gc, m, 0};
    cui_call(CUI_FN_INIT_ABILITY_SLOT, 3, a);  /* White Magic and the like: the step the hero still knows */
    cui_call(CUI_FN_SET_JOB_STATUS, 3, a);
    for (int i = 0; i < 2; i++) {
        const uint64_t cur = m + (i ? M_MP : M_HP), max = m + (i ? M_MPMAX : M_HPMAX);
        if (cui_rd32(cur) > cui_rd32(max)) cui_wr32(cur, cui_rd32(max));
    }
    rt_log("job points: hero %d: %d to %d points, free levels %d to %d, %d skills forgotten, %d set abilities out%s\n", hero, e->was.points, e->now.points, e->was.reach[0], e->now.reach[0], ngone, ndrop,
           equip ? ", equipment into the bag" : "");
    return JW_DONE;
}
static int page_member(uint64_t gc) {  /* the hero a page of the menu shows */
    const int p = cui_rd32(gc + GC_PARTY), slot = cui_rd32(gc + cui_off(CUI_GAME_MENU) + 0x38);
    const int id = p < 0 || p > 2 || slot < 0 || slot > 7 ? -1 : cui_rd32(gc + GC_PARTY + 4 + 0x20u * (uint32_t)p + 4u * (uint32_t)slot);
    return id < HEROES ? id : -1;
}
int jobwork_page(void) {
    const uint64_t gc = game(), menu = gc + cui_off(CUI_GAME_MENU);
    if (!gc || !cui_rd8(menu) || cui_rd8(gc + cui_off(CUI_GAME_4DEF0)) || cui_rd8(gc + cui_off(CUI_GAME_4E0C8))) return -1;  /* no menu; a dialog; the save screen */
    if (cui_rd32(menu + 4) != 1 || cui_rd32(menu + cui_off(CUI_MENU_10)) != 1 || cui_rd32(menu + cui_off(CUI_MENU_14)) != 1) return -1;  /* it opens or closes; another page, or on the way to one */
    if ((unsigned)cui_rd32(menu + cui_off(CUI_MENU_40)) > 1 || mapnow_script()) return -1;
    return page_member(gc);
}
static int g_asked = -1;
void jobwork_ask(void) { g_asked = jobwork_page(); }
int jobwork_asked(void) { const int h = g_asked; g_asked = -1; return h; }
void jobwork_frame(void) {
    /* one hero (the name twice), several for the same reason */
    static const char *const one[] = {[JW_CHANGED] = "%.30s's job points didn't change, because something about %.30s changed first. Please try again.",
                                      [JW_BAG] = "%.30s's job points didn't change. %.30s would have to take off equipment, but the bag is full.",
                                      [JW_LOCKED] = "%.30s's job points didn't change. %.30s would have to take off equipment, and that isn't possible right now."};
    static const char *const more[] = {[JW_CHANGED] = " Something changed first. Please try again.", [JW_BAG] = " Your heroes would have to take off equipment, but the bag is full.",
                                       [JW_LOCKED] = " Your heroes would have to take off equipment, and that isn't possible right now."};
    int any = 0, failed = 0, reason = 0;
    for (int h = 0; h < HEROES; h++) any |= g_wish[h].state == JW_WAITING;
    if (!any) return;
    const uint64_t gc = game();
    const int page = jobwork_page() >= 0;
    if (!gc || !job_rec(gc, 0) || (!page && !mapnow_quiet())) return;  /* (never while a talk or a scene runs: it goes on with the heroes it began with) */
    for (int h = 0; h < HEROES; h++) {
        if (g_wish[h].state != JW_WAITING) continue;
        const int st = g_wish[h].state = carry_out(gc, h);
        if (st == JW_DONE) continue;
        rt_log("job points: hero %d: not done (%d)\n", h, st);
        const char *name = cui_cstr(member(gc, h));
        reason = !failed || reason == st ? st : JW_NONE;
        if (!failed++) snprintf(anyjob_note, sizeof anyjob_note, one[st], name, name);  /* (shown over the field, promptbar.c) */
        else snprintf(anyjob_note, sizeof anyjob_note, "Some job points didn't change.%s", reason ? more[reason] : "");
        anyjob_note_menu = page;  /* (said on that page then) */
    }
}

static void cap_note(uint64_t name, int top) {  /* the line on the Job page, name 0 = away with it */
    static int up;
    if (name) snprintf(anyjob_note, sizeof anyjob_note, "%.40s can't go past level %d in this run.", cui_cstr(name), top);
    else if (up) snprintf(anyjob_note, sizeof anyjob_note, "-");
    up = name != 0; anyjob_note_menu = up;
}
int jobwork_cap(uint64_t menu, uint8_t keep[JP_JOBS]) {
    static int told = -1;
    const uint64_t gc = game();
    if (!g_rule.tops || !gc || menu != gc + cui_off(CUI_GAME_MENU)) return -1;
    if (cui_rd32(menu + cui_off(CUI_MENU_40)) != 1 || cui_rd32(menu + cui_off(CUI_MENU_24)) != 1) { if (told >= 0) cap_note(0, 0); told = -1; return -1; }  /* the job list, for "Max JLV up" */
    const int id = page_member(gc);
    if (id < 0) return -1;
    const uint64_t m = member(gc, id);
    for (int j = 0; j < JP_JOBS; j++) {
        keep[j] = cui_rd8(m + M_REACH + (uint64_t)j);
        if (j >= JP_FIRST && j <= JP_LAST && keep[j] >= g_rule.top[j]) cui_wr8(m + M_REACH + (uint64_t)j, JP_TOP);
    }
    const int at = cui_rd32(menu + cui_off(CUI_MENU_28)), n = cui_rd32(menu + 0x3c0), job = at >= 0 && at < n && n <= JP_JOBS ? cui_rd32(menu + 0x370 + 4u * (uint32_t)at) : -1;
    if (told != id * JP_JOBS + job) {
        told = id * JP_JOBS + job;
        const uint64_t name = job >= JP_FIRST && job <= JP_LAST && g_rule.top[job] < JP_TOP && keep[job] >= g_rule.top[job] ? cui_rd_ptr(job_rec(gc, job)) : 0;
        cap_note(name, job >= 0 ? g_rule.top[job] : 0);
    }
    return id;
}
void jobwork_uncap(int hero, const uint8_t keep[JP_JOBS]) {
    const uint64_t gc = game();
    if (gc && hero >= 0) for (int j = 0; j < JP_JOBS; j++) cui_wr8(member(gc, hero) + M_REACH + (uint64_t)j, keep[j]);
}

void jobwork_drop(void) {
    for (int h = 0; h < HEROES; h++) if (g_wish[h].state == JW_WAITING) rt_log("job points: hero %d: another game begins, the change that waited is dropped\n", h);
    memset(g_wish, 0, sizeof g_wish);
    g_title = 0;
}
/* the free levels of a new game's heroes. again = the setting was changed on the title: they are written once more, 3 too. Never once a map or a battle runs */
static void write_free(int again) {
    const uint64_t gc = game();
    if (!gc || (!again && g_rule.free == JP_FREE && !g_rule.tops)) return;
    if (again && cui_rd32(gc + cui_off(CUI_GAME_175F8)) != 1) { g_title = 0; return; }
    for (int id = 0; id < HEROES; id++)
        for (int j = 0; j < JP_JOBS; j++) {
            const int raise = j >= JP_FIRST && j <= JP_LAST;
            if (j && !raise) continue;  /* entry 0 keeps the number; Freelancer's and the guests' stay the game's */
            cui_wr8(member(gc, id) + M_REACH + (uint64_t)j, (uint8_t)(raise && g_rule.tops && g_rule.top[j] < g_rule.free ? g_rule.top[j] : g_rule.free));
        }
    rt_log("job points: a new game with %d free levels%s\n", g_rule.free, again ? " (changed on the title)" : "");
}
void jobwork_new_game(void) {
    jobwork_drop();  /* (the title too) */
    write_free(0);
    g_title = 1;
}

/* ---- the story */
static int amount_here(int hero, int amount) {
    int scen = -1, map = -1;
    if (!mapnow_where(&scen, &map)) return amount;
    const jg_story *s = story();
    const int i = jg_gift(s, scen, map, hero);
    return jp_story(g_rule.story, g_rule.seed, hero / 4, i >= 0 && jg_even(s) ? &s->side[hero / 4] : NULL, i, amount);
}
int jobwork_gift(int id, int amount) {
    if (!jobwork_story_on() || amount <= 0) return amount;
    const int n = amount_here(id >= 0 && id < HEROES ? id : 0, amount);
    if (id >= 0 && id < HEROES) rt_log("job points: hero %d gets %d instead of %d\n", id, n, amount);
    return n;
}

/* which entries of the chapter's texts tell of points: by the English words, whatever language is shown */
static uint8_t g_tells[1024];  /* bits */
void jobwork_table(const uint8_t *t, size_t limit, int per, int nlang) {
    const uint8_t *p = t + 2, *end = t + limit;
    memset(g_tells, 0, sizeof g_tells);
    if (!t || limit < 2 || per < 1 || nlang < 2) return;
    const int n = t[0] << 8 | t[1];
    for (int i = 0; i < n && i < (int)sizeof g_tells * 8; i++)
        for (int k = 0; k < per * nlang; k++) {
            if (end - p < 3) return;
            const size_t len = (size_t)(p[0] << 8 | p[1]);
            if ((size_t)(end - p) < len + 3) return;
            if (k == per)  /* English, the text itself */
                for (size_t c = 0; c + 14 <= len; c++) if (!memcmp(p + 2 + c, " JP (Job Points", 14)) { g_tells[i >> 3] |= (uint8_t)(1u << (i & 7)); break; }
            p += len + 3;
        }
}
/* a digit at s: its value and its length (the wide digits of Japanese and Chinese have three bytes) */
static int digit(const char *s, int *len) {
    const unsigned char *u = (const unsigned char *)s;
    if (u[0] >= '0' && u[0] <= '9') { *len = 1; return u[0] - '0'; }
    if (u[0] == 0xef && u[1] == 0xbc && u[2] >= 0x90 && u[2] <= 0x99) { *len = 3; return u[2] - 0x90; }
    return -1;
}
const char *jobwork_text(int entry, const char *text) {
    static char out[1024];
    if (!jobwork_story_on() || !text || entry < 0 || entry >= (int)sizeof g_tells * 8 || !(g_tells[entry >> 3] >> (entry & 7) & 1)) return NULL;
    const char *at = NULL, *end = NULL;
    int was = 0, wide = 0, tag = 0, d, len;
    for (const char *s = text; *s; s++) {
        if (*s == '<') tag++;
        else if (*s == '>' && tag) tag--;
        else if (!tag && (d = digit(s, &len)) >= 0) {  /* the last number is the points: a hero's name, already in the text here, can have one too ("Nr5's party receives 4 JP") */
            for (was = 0, at = s; (d = digit(s, &len)) >= 0 && was < 1000; s += len) { was = was * 10 + d; wide = len == 3; }
            end = s--;
        }
    }
    if (!at) return NULL;
    int scen, map, hero = 0;
    if (mapnow_where(&scen, &map) && jg_gift(story(), scen, map, 0) < 0 && jg_gift(story(), scen, map, 4) >= 0) hero = 4;
    char num[16], big[48] = "";
    snprintf(num, sizeof num, "%d", amount_here(hero, was));
    if (wide) for (int i = 0; num[i]; i++) snprintf(big + 3 * i, sizeof big - 3 * (size_t)i, "\xef\xbc%c", 0x90 + num[i] - '0');
    const int n = snprintf(out, sizeof out, "%.*s%s%s", (int)(at - text), text, wide ? big : num, end);
    return n > 0 && n < (int)sizeof out ? out : NULL;
}
