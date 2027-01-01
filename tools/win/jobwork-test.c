/* Unit test of src/runtime/jobwork.c: job points written to and read from a made-up game memory (tools/ci/host-checks.sh runs it, once for each version's
 * layout). The engine's side is made up here: its header is left out, its functions are the ones below.
 *   cc -O1 -g -fsanitize=address,undefined -Wall -Werror [-DFFD_V113] -o jobwork-test tools/win/jobwork-test.c && ./jobwork-test */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CUI_ENG_H  /* not the real one */
enum { CUI_IMG_MYAPPLET, CUI_GAME_MENU, CUI_MENU_24, CUI_MENU_28, CUI_MENU_40, CUI_GAME_175F8, CUI_GAME_4DEF0, CUI_GAME_4E0C8, CUI_MENU_10, CUI_MENU_14 };
enum { CUI_FN_EQUIP_FITS_BAG, CUI_FN_CHANGE_JOB, CUI_FN_INIT_ABILITY_SLOT, CUI_FN_SET_JOB_STATUS, CUI_FN_COUNT };
static uint8_t g_mem[0x60000];  /* an address = a place in it */
static uint64_t cui_img(int i) { (void)i; return 0x10; }
static uint32_t cui_off(int i) { return i == CUI_MENU_24 ? 0x24 : i == CUI_MENU_28 ? 0x28 : i == CUI_GAME_175F8 ? 0x16000 : i == CUI_GAME_4DEF0 ? 0x16010 : i == CUI_GAME_4E0C8 ? 0x16020 : i == CUI_MENU_10 ? 0x10 : i == CUI_MENU_14 ? 0x14 : 0x40; }
static uint8_t cui_rd8(uint64_t a) { return g_mem[a]; }
static uint16_t cui_rd16(uint64_t a) { return (uint16_t)(g_mem[a] | g_mem[a + 1] << 8); }
static int32_t cui_rd32(uint64_t a) { int32_t v; memcpy(&v, g_mem + a, 4); return v; }
static uint64_t cui_rd_ptr(uint64_t a) { uint32_t v; memcpy(&v, g_mem + a, 4); return v; }
static void cui_wr8(uint64_t a, uint8_t v) { g_mem[a] = v; }
static void cui_wr32(uint64_t a, int32_t v) { memcpy(g_mem + a, &v, 4); }
static const char *cui_cstr(uint64_t a) { return (const char *)g_mem + a; }
static uint64_t cui_call(int fn, int n, const uint64_t *a);
#include "../../src/runtime/jobpoints.c"
#include "../../src/runtime/jobgifts.c"
#include "../../src/runtime/jobwork.c"

static int g_fail, g_idle = 1, g_any, g_scen = 1, g_map = 7, g_room = 1, g_calls[CUI_FN_COUNT];
#define OK(c, name) do { if (c) printf("PASS %s\n", name); else { printf("FAIL %s\n", name); g_fail = 1; } } while (0)
char anyjob_note[480];
int anyjob_note_menu;
void rt_log(const char *f, ...) { (void)f; }
int mapnow_quiet(void) { return g_idle; }  /* (the walking question of its own: mapnow.c, mapnow113.c) */
static int g_script;
int mapnow_script(void) { return g_script; }
void rt_enhance_recompute(void) {}
int anyjob_mode(void) { return g_any; }
int mapnow_where(int *s, int *m) { *s = g_scen; *m = g_map; return 1; }
const char *edge_obb(void) { return "x"; }
void *ffobb_open(const char *p) { (void)p; return NULL; }  /* no archive: every gift is unknown, no skill is the story's */
void ffobb_close(void *h) { (void)h; }
uint8_t *ffobb_read(void *h, const char *n, size_t *l) { (void)h; (void)n; (void)l; return NULL; }

enum { APP = 0x100, GC = 0x200, JOBS = 0x50000, ABIL = 0x52000 };
static uint64_t me(int h) { return (uint64_t)GC + GC_MEMBERS + (uint64_t)h * M_SIZE; }
static int slot(int h, int s) { return (int16_t)cui_rd16(me(h) + M_SLOT + 2 * (uint64_t)s); }
static uint64_t cui_call(int fn, int n, const uint64_t *a) {
    (void)n;
    g_calls[fn]++;
    if (fn == CUI_FN_EQUIP_FITS_BAG) return 0xbad00000000ull | (uint64_t)g_room;  /* (1.1.3: the upper half is another register's rest. An address must never be taken from a call) */
    if (fn == CUI_FN_CHANGE_JOB) for (int s = 0; s < SLOTS; s++) wr16(a[1] + M_SLOT + 2 * (uint64_t)s, 0);
    if (fn == CUI_FN_SET_JOB_STATUS) { cui_wr32(a[1] + M_HPMAX, 80); cui_wr32(a[1] + M_MPMAX, 20); }
    return 0;
}
static void give(int job, int level, int kind, int id) {
    cui_wr8(JOBS + (uint64_t)job * JOB_SIZE + J_KIND + (uint64_t)(level - 1), (uint8_t)kind);
    wr16(JOBS + (uint64_t)job * JOB_SIZE + J_GIVES + 2 * (uint64_t)(level - 1), id);
}
static int has(int h, int kind, int id) { return bit_of(me(h) + (kind == JG_ABILITY ? M_ABILITY : M_MAGIC), id); }
static void learn(int h, int kind, int id) { const uint64_t a = me(h) + (kind == JG_ABILITY ? M_ABILITY : M_MAGIC) + (uint64_t)(id >> 3); cui_wr8(a, (uint8_t)(cui_rd8(a) | 1 << (id & 7))); }
/* four heroes; hero 0 is a Warrior (2) of level 12 who can reach 15, a Monk (3) of level 5. Three free levels, 2 points */
static void world(void) {
    memset(g_mem, 0, sizeof g_mem);
    memset(g_calls, 0, sizeof g_calls);
    memset(g_wish, 0, sizeof g_wish);
    g_idle = g_room = 1; g_any = 0;
    cui_wr32(0x10, APP); cui_wr32(APP, GC); cui_wr32(GC + GC_JOBS, JOBS); cui_wr32(GC + GC_ABILREC, ABIL);
    for (int s = 0; s < 8; s++) cui_wr32(GC + GC_PARTY + 4 + 4 * (uint64_t)s, s < 4 ? s : s == 4 ? 9 : -1);  /* 9: a guest */
    for (int j = 2; j <= 18; j++) {
        const uint64_t r = JOBS + (uint64_t)j * JOB_SIZE;
        cui_wr8(r + J_FLAGS, 1); cui_wr8(r + J_SLOTS, 2); cui_wr8(r + J_SIDE, j < 9 ? 3 : j & 1 ? 1 : 2);
        give(j, 10, GIVES_SLOT, 1); give(j, 19, GIVES_SLOT, 1);
    }
    give(2, 4, JG_ABILITY, 40); give(2, 8, JG_ABILITY, 41); give(2, 12, JG_ABILITY, 42); give(3, 5, JG_SPELL, 200); give(3, 4, JG_ABILITY, 41);
    for (int i = 0; i < 0x80; i++) cui_wr8(ABIL + (uint64_t)i * ABIL_SIZE + A_SIZE, 1);
    cui_wr8(GC + GC_LEARNED, 0xfc); cui_wr8(GC + GC_LEARNED + 1, 0x07);  /* jobs 2 .. 10 found: 9 is Light's, 10 Dark's */
    for (int h = 0; h < 8; h++) {
        cui_wr8(me(h) + M_JOBS, 1); cui_wr8(me(h) + M_SIDE, h < 4 ? 1 : 2); cui_wr8(me(h) + M_JOB, 2);
        for (int j = 0; j < 20; j++) cui_wr8(me(h) + M_REACH + (uint64_t)j, 3);
    }
    memcpy(g_mem + me(0), "Sol", 4);
    cui_wr32(me(0) + M_POINTS, 2);
    cui_wr8(me(0) + M_LEVEL + 2, 12); cui_wr8(me(0) + M_REACH + 2, 15); wr16(me(0) + M_AP + 4, 33);
    cui_wr8(me(0) + M_LEVEL + 3, 5); cui_wr8(me(0) + M_REACH + 3, 5);
    wr16(me(0) + M_NSLOT, 3);
    cui_wr32(me(0) + M_HP, 100); cui_wr32(me(0) + M_MP, 10);
    learn(0, JG_ABILITY, 40); learn(0, JG_ABILITY, 41); learn(0, JG_ABILITY, 42); learn(0, JG_SPELL, 200); learn(0, JG_ABILITY, 50);
    wr16(me(0) + M_SLOT, 50); wr16(me(0) + M_SLOT + 2, 42); wr16(me(0) + M_SLOT + 4, 40);  /* two slots, and the third from level 10 */
}
static void world2(void) {  /* hero 0's waiting change now takes an ability along that allows equipment, and the bag is full */
    jp_take_job(&g_wish[0].e, 2); g_wish[0].e.now.level[2] = g_wish[0].e.now.reach[2] = 3; cui_wr8(ABIL + 40 * ABIL_SIZE + A_EQUIP, 4); g_room = 0;
}
static jp_edit begin(int all) { jp_hero h; uint32_t jobs; jp_edit e; jobwork_read(0, &h, &jobs); jp_open(&e, &h, jobs, NULL, all, 1); return e; }
static void done(const jp_edit *e, int forget) { jobwork_apply(0, e, forget); jobwork_frame(); }

static size_t g_n;
static uint8_t g_t[4096];
static void str(const char *s) { const size_t l = strlen(s); g_t[g_n++] = (uint8_t)(l >> 8); g_t[g_n++] = (uint8_t)l; memcpy(g_t + g_n, s, l + 1); g_n += l + 1; }
static void entry(const char *en) { for (int k = 0; k < 12; k++) str(k == 2 ? en : k == 3 ? "Name" : "?"); }

int main(void) {
    jp_hero h;
    uint32_t jobs;
    uint8_t ids[8];
    jw_skill sk[8];
    world();
    OK(jobwork_heroes(ids) == 4 && ids[0] == 0 && ids[3] == 3, "the party's heroes, without the guest");
    {  /* a party with an empty place, as the story leaves it: hero 0, nobody, 3, 2, 1 (the owner's save of 12-31: only the first was found) */
        static const int gap[8] = {0, -1, 3, 2, 1, -1, -1, 9};
        int was[8];
        for (int s = 0; s < 8; s++) { was[s] = cui_rd32(GC + GC_PARTY + 4 + 4 * (uint64_t)s); cui_wr32(GC + GC_PARTY + 4 + 4 * (uint64_t)s, gap[s]); }
        OK(jobwork_heroes(ids) == 4 && ids[0] == 0 && ids[1] == 3 && ids[2] == 2 && ids[3] == 1, "a party with an empty place in it: all its heroes, in its order");
        for (int s = 0; s < 8; s++) cui_wr32(GC + GC_PARTY + 4 + 4 * (uint64_t)s, was[s]);
        jobwork_heroes(ids);
    }
    OK(jobwork_read(0, &h, &jobs) && h.points == 2 && h.level[2] == 12 && h.reach[2] == 15 && h.ap[2] == 33 && h.reach[0] == 3, "a hero is read");
    OK(jobs == 0x3fc, "the jobs that were found, Light's own only");
    g_any = AJ_TWO; jobwork_read(0, &h, &jobs);
    OK(jobs == 0x7fc, ".. both sides' with any job for either side");
    g_any = 0;
    OK(!jobwork_read(9, &h, &jobs) && !jobwork_read(-1, &h, &jobs), "no such hero");

    uint8_t *before = malloc(sizeof g_mem);
    if (!before) return 2;
    jp_edit e = begin(0);
    jp_take_job(&e, 2); jp_right(&e, 4);
    memcpy(before, g_mem, sizeof g_mem);
    g_idle = 0; done(&e, 0);
    OK(jobwork_state(0) == JW_WAITING && !memcmp(before, g_mem, sizeof g_mem), "Done waits for a quiet moment on the field");
    g_idle = 1; jobwork_frame();
    OK(jobwork_state(0) == JW_DONE && cui_rd32(me(0) + M_POINTS) == 4 && cui_rd8(me(0) + M_REACH + 2) == 12 && cui_rd8(me(0) + M_LEVEL + 2) == 12 && cui_rd8(me(0) + M_REACH + 4) == 4,
       "points for levels not reached yet move to another job");
    OK(slot(0, 0) == 50 && slot(0, 1) == 42 && slot(0, 2) == 40 && !g_calls[CUI_FN_CHANGE_JOB] && g_calls[CUI_FN_SET_JOB_STATUS] == 1, ".. and the set abilities stay");
    OK(cui_rd8(me(0) + M_REACH) == 3 && !memcmp(before + me(1), g_mem + me(1), 7 * M_SIZE), ".. entry 0 and the other heroes are untouched");
    OK(cui_rd32(me(0) + M_HP) == 80 && cui_rd32(me(0) + M_MP) == 10, "HP over the new maximum come down, MP under it stay");
    memcpy(before, g_mem, sizeof g_mem);
    jobwork_frame();
    OK(!memcmp(before, g_mem, sizeof g_mem), "it is done once");

    world(); cui_wr8(ABIL + 42 * ABIL_SIZE + A_EQUIP, 4); e = begin(1); jp_take_job(&e, 2);
    OK(!jobwork_undresses(0, &e, 1), "an ability that allows equipment would go, but the hero wears nothing: nothing to say");
    wr16(me(0) + M_ITEMS + 6, 216); memcpy(before, g_mem, sizeof g_mem);
    OK(jobwork_undresses(0, &e, 1) && !memcmp(before, g_mem, sizeof g_mem), ".. they wear something: it comes off, and asking changes nothing");
    OK(!jobwork_undresses(0, &e, 0), ".. the ability is kept and still has its slot: it doesn't");
    wr16(me(0) + M_SLOT + 2, 40); wr16(me(0) + M_SLOT + 4, 42);
    OK(jobwork_undresses(0, &e, 0), ".. kept, but its slot goes: it does");
    e = begin(0); jp_right(&e, 4);
    OK(!jobwork_undresses(0, &e, 1), ".. a point moved, no level lost: it doesn't");
    g_idle = 0; e = begin(1); jp_take_job(&e, 2); jobwork_apply(0, &e, 1); e = begin(1); jp_extra(&e, 5);
    OK(jobwork_undresses(0, &e, 0), ".. a change that waits already counts too");
    g_idle = 1; jobwork_frame();
    OK(jobwork_state(0) == JW_DONE && g_calls[CUI_FN_CHANGE_JOB] == 1, ".. and that is what then happens");

    world(); e = begin(1); jp_take_job(&e, 2);
    OK(e.now.level[2] == 3 && jobwork_slots_lost(0, &e) == 1, "taking all back: level 3, one slot goes");
    OK(jobwork_lost(0, &e, sk, 8) == 2 && sk[0].id == 40 && sk[1].id == 42 && sk[1].job == 2, "what would be forgotten: not the one another job still gives");
    OK(jobwork_lost(0, &e, sk, 1) == 2, ".. counted past the list's end");
    done(&e, 0);
    OK(jobwork_state(0) == JW_DONE && has(0, JG_ABILITY, 40) && has(0, JG_ABILITY, 42) && slot(0, 1) == 42 && slot(0, 2) == 0 && cui_rd16(me(0) + M_AP + 4) == e.now.ap[2] && e.now.ap[2] != 33 && g_calls[CUI_FN_INIT_ABILITY_SLOT] == 1, "Keep: nothing is forgotten, the lost slot is emptied");
    world(); e = begin(1); jp_take_job(&e, 2); done(&e, 1);
    OK(!has(0, JG_ABILITY, 40) && !has(0, JG_ABILITY, 42) && has(0, JG_ABILITY, 41) && has(0, JG_ABILITY, 50) && has(0, JG_SPELL, 200), "Forget: only what those levels gave");
    OK(slot(0, 0) == 50 && slot(0, 1) == 0 && slot(0, 2) == 0, ".. and it leaves its slot");
    world(); e = begin(1); jp_take_job(&e, 3); done(&e, 1);
    OK(!has(0, JG_SPELL, 200) && has(0, JG_ABILITY, 41), "a spell is forgotten, the ability the Warrior still gives is not");
    world(); cui_wr8(GC + GC_ABILITIES + 40 / 8, 1 << (40 % 8)); wr16(me(0) + M_SLOT + 2, 40); e = begin(1); jp_take_job(&e, 2); done(&e, 1);
    OK(slot(0, 1) == 40, "an ability everyone knows stays set");

    world(); cui_wr8(ABIL + 42 * ABIL_SIZE + A_EQUIP, 4); e = begin(1); jp_take_job(&e, 2); done(&e, 1);
    OK(jobwork_state(0) == JW_DONE && g_calls[CUI_FN_CHANGE_JOB] == 1 && slot(0, 0) == 50 && slot(0, 1) == 0, "an ability that allows equipment goes: the equipment into the bag, the others stay set");
    world(); cui_wr8(ABIL + 42 * ABIL_SIZE + A_EQUIP, 4); g_room = 0; e = begin(1); jp_take_job(&e, 2); memcpy(before, g_mem, sizeof g_mem); done(&e, 1);
    OK(jobwork_state(0) == JW_BAG && !memcmp(before, g_mem, sizeof g_mem), ".. the bag is full: nothing is changed");
    g_room = 1; cui_wr32(me(0) + M_LOCK, 1); memcpy(before, g_mem, sizeof g_mem); done(&e, 1);
    OK(jobwork_state(0) == JW_LOCKED && !memcmp(before, g_mem, sizeof g_mem), ".. the story holds the equipment: nothing is changed");
    world(); wr16(me(0) + M_SLOT + 2, 51); wr16(me(0) + M_SLOT + 4, -1); cui_wr8(ABIL + 51 * ABIL_SIZE + A_SIZE, 2); e = begin(1); jp_take_job(&e, 2); done(&e, 0);
    OK(slot(0, 1) == 0 && slot(0, 2) == 0 && slot(0, 0) == 50, "an ability of two slots that no longer fits goes as a whole");
    OK(!strcmp(anyjob_note, "Sol's job points didn't change. Sol would have to take off equipment, and that isn't possible right now."), ".. and the player is told");
    for (int same = 0; same < 2; same++) {
        world(); g_idle = 0; e = begin(0); jp_right(&e, 4); done(&e, 0);
        jobwork_read(1, &h, &jobs); jp_edit f; jp_open(&f, &h, jobs, NULL, 1, 1); jp_extra(&f, 7); jobwork_apply(1, &f, 0);
        cui_wr32(me(1) + M_POINTS, 3);
        if (same) cui_wr32(me(0) + M_POINTS, 1); else { world2(); }
        g_idle = 1; jobwork_frame();
        OK(!strcmp(anyjob_note, same ? "Some job points didn't change. Something changed first. Please try again." : "Some job points didn't change."), same ? "two heroes, one reason" : "two heroes, two reasons");
    }
    world(); g_idle = 0; e = begin(1); jp_take_job(&e, 2); done(&e, 1); jobwork_read(0, &h, &jobs);
    OK(h.level[2] == 3 && cui_rd8(me(0) + M_LEVEL + 2) == 12, "the page opened again shows what is waited for");
    e = begin(1); jp_right(&e, 5); done(&e, 1);
    jobwork_read(1, &h, &jobs); jp_edit f; jp_open(&f, &h, jobs, NULL, 1, 1); jp_extra(&f, 7); jobwork_apply(1, &f, 0);
    g_idle = 1; jobwork_frame();
    OK(jobwork_state(0) == JW_DONE && jobwork_state(1) == JW_DONE && cui_rd32(me(1) + M_POINTS) == 7 && cui_rd8(me(0) + M_REACH + 5) == 4 && cui_rd8(me(0) + M_LEVEL + 2) == 3 && !has(0, JG_ABILITY, 42),
       "two changes of one hero and one of another, all carried out");
    world(); g_idle = 0; e = begin(1); jp_take_job(&e, 2); done(&e, 1); e = begin(0); jp_extra(&e, 10); done(&e, 0); g_idle = 1; jobwork_frame();
    OK(jobwork_state(0) == JW_DONE && !has(0, JG_ABILITY, 40) && !has(0, JG_ABILITY, 42) && cui_rd32(me(0) + M_POINTS) == 24, "extra points while a Done that forgets waits: it still forgets");
    world(); give(3, 5, JG_ABILITY, 42); e = begin(1); jp_take_all(&e);
    OK(jobwork_lost(0, &e, sk, 8) == 3 && sk[1].id == 41 && sk[2].id == 42, "two lost jobs that taught the same: it is counted once");
    world(); cui_wr32(GC + GC_ABILREC, ABIL); cui_wr32(GC + GC_SPELLREC, ABIL + 0x3000); cui_wr32(ABIL + 42 * ABIL_SIZE, 0x5f000); cui_wr32(ABIL + 0x3000 + 200 * SPELL_SIZE, 0x5f010);
    memcpy(g_mem + 0x5f000, "Doublehand", 11); memcpy(g_mem + 0x5f010, "Cure", 5);
    OK(!strcmp(jobwork_name(JG_ABILITY, 42), "Doublehand") && !strcmp(jobwork_name(JG_SPELL, 200), "Cure") && !*jobwork_name(JG_SPELL, 3), "the names of an ability and a spell");
    world(); g_idle = 0; e = begin(1); jp_take_job(&e, 2); done(&e, 1); jobwork_new_game(); g_idle = 1; memcpy(before, g_mem, sizeof g_mem); jobwork_frame();
    OK(!memcmp(before, g_mem, sizeof g_mem), "another game begins: what waited is dropped");
    world(); wr16(me(0) + M_SLOT + 6, 41); e = begin(0); jp_right(&e, 4); done(&e, 1);
    OK(slot(0, 3) == 41, "a moved point never takes a set ability out, whatever our count says");
    world(); wr16(me(0) + M_NSLOT, 4); e = begin(1); jp_take_job(&e, 2); done(&e, 0);
    OK(jobwork_state(0) == JW_DONE && slot(0, 2) == 40, ".. nor a lost level when the hero's own number isn't ours");
    world(); g_idle = 0; e = begin(0); jp_right(&e, 4); done(&e, 0); jobwork_drop(); g_idle = 1; jobwork_frame();
    OK(jobwork_state(0) == JW_NONE && cui_rd8(me(0) + M_REACH + 4) == 3, "a save is loaded: what waited is dropped");
    world(); e = begin(0); jp_right(&e, 4); cui_wr32(me(0) + M_POINTS, 3); memcpy(before, g_mem, sizeof g_mem); done(&e, 0);
    OK(jobwork_state(0) == JW_CHANGED && !memcmp(before, g_mem, sizeof g_mem), "the hero got a point since the page opened: nothing is changed");

    world(); e = begin(1); OK(jp_set_free(&e, 5) == JP_OK && (done(&e, 0), jobwork_state(0) == JW_DONE) && cui_rd8(me(0) + M_REACH) == 5 && cui_rd8(me(0) + M_REACH + 4) == 5 && cui_rd8(me(1) + M_REACH) == 3,
       "Change free levels: written into entry 0, for this hero");
    world(); jobwork_set(0, 0, 3, NULL); memcpy(before, g_mem, sizeof g_mem); jobwork_new_game();
    OK(!memcmp(before, g_mem, sizeof g_mem), "a new game with the game's own 3 free levels: nothing is written");
    jobwork_set(0, 0, 6, NULL); cui_wr8(me(1) + M_REACH + 1, 20); jobwork_new_game();
    OK(cui_rd8(me(0) + M_REACH) == 6 && cui_rd8(me(7) + M_REACH + 18) == 6 && cui_rd8(me(1) + M_REACH + 1) == 20 && cui_rd8(me(0) + M_REACH + 19) == 3 && cui_rd8(me(8) + M_REACH) == 0,
       ".. with 6: entry 0 and the jobs that can be raised, nothing else");
    uint8_t top[20]; memset(top, 20, sizeof top); top[5] = 2;
    jobwork_set(0, 0, 6, top); jobwork_new_game();
    OK(cui_rd8(me(0) + M_REACH + 5) == 2 && cui_rd8(me(0) + M_REACH + 6) == 6 && jobwork_tops()[5] == 2, ".. a run's top below them");

    {   /* our page opened on the game's Job page: it says when, and the change is carried out there */
        const uint64_t menu = GC + 0x40; const int bad_state[] = {2, 10, -1};
        world(); g_idle = 0; cui_wr8(menu, 1); cui_wr32(menu + 4, 1); cui_wr32(menu + 0x10, 1); cui_wr32(menu + 0x14, 1); cui_wr32(menu + 0x38, 1);
        const int who = cui_rd32(GC + GC_PARTY + 4 + 4);
        OK(who > 0 && jobwork_page() == who && (cui_wr32(menu + 0x40, 1), jobwork_page() == who), "the Job page, at its choice and at its list: the hero it shows");
        int no = 0;
        for (int i = 0; i < 3; i++) { cui_wr32(menu + 0x40, bad_state[i]); no += jobwork_page() == -1; }
        cui_wr32(menu + 0x40, 1);
        cui_wr32(menu + 0x14, 2); no += jobwork_page() == -1; cui_wr32(menu + 0x14, 1); cui_wr32(menu + 0x10, 6); no += jobwork_page() == -1; cui_wr32(menu + 0x10, 1);
        cui_wr32(menu + 4, 2); no += jobwork_page() == -1; cui_wr32(menu + 4, 1); cui_wr8(menu, 0); no += jobwork_page() == -1; cui_wr8(menu, 1);
        cui_wr8(GC + 0x16010, 1); no += jobwork_page() == -1; cui_wr8(GC + 0x16010, 0); cui_wr8(GC + 0x16020, 1); no += jobwork_page() == -1; cui_wr8(GC + 0x16020, 0);
        g_script = 1; no += jobwork_page() == -1; g_script = 0;
        OK(no == 10, "not while it compares two jobs, asks, opens, closes or changes, nor with a dialog, the save screen or a script");
        jobwork_ask(); OK(jobwork_asked() == who && jobwork_asked() == -1, "asked for once"); cui_wr32(menu + 0x40, 2); jobwork_ask(); OK(jobwork_asked() == -1, ".. and not from another place");
        e = begin(0); jp_right(&e, 4); done(&e, 0); OK(jobwork_state(0) == JW_WAITING, "two jobs are compared: the change waits");
        cui_wr32(menu + 0x40, 1); jobwork_frame(); OK(jobwork_state(0) == JW_DONE && cui_rd8(me(0) + M_REACH + 4) == 4, ".. at the list it is carried out");
        g_idle = 1; jobwork_drop();
    }
    {   /* the title: Free levels changed there, before "New Game" */
        const uint64_t scene = GC + cui_off(CUI_GAME_175F8);
        world(); cui_wr32(scene, 1); jobwork_set(0, 0, 3, NULL); jobwork_new_game(); jobwork_set(0, 0, 8, NULL);
        OK(cui_rd8(me(0) + M_REACH) == 8 && cui_rd8(me(7) + M_REACH + 18) == 8 && cui_rd8(me(0) + M_REACH + 1) != 8 && cui_rd8(me(8) + M_REACH) == 0, "3 to 8 on the title: the next new game has 8");
        jobwork_set(0, 0, 3, NULL);
        OK(cui_rd8(me(0) + M_REACH) == 3 && cui_rd8(me(7) + M_REACH + 18) == 3, ".. and back to 3");
        jobwork_set(0, 0, 8, NULL); jobwork_drop(); memcpy(before, g_mem, sizeof g_mem); jobwork_set(0, 0, 5, NULL);
        OK(!memcmp(before, g_mem, sizeof g_mem), "a save was read, the title still stands: nothing is written");
        world(); cui_wr32(scene, 1); jobwork_new_game(); cui_wr32(scene, 3); memcpy(before, g_mem, sizeof g_mem); jobwork_set(0, 0, 8, NULL);
        OK(!memcmp(before, g_mem, sizeof g_mem), "the new game is being played: nothing is written");
        jobwork_set(0, 0, 3, NULL); jobwork_drop();
    }
    {   /* the game's own Job page, "Max JLV up", in a run with top levels */
        const uint64_t menu = GC + 0x40; uint8_t keep[JP_JOBS], reach[JP_JOBS];
        world(); cui_wr32(menu + 0x40, 1); cui_wr32(menu + 0x24, 1); cui_wr32(menu + 0x3c0, 2); cui_wr32(menu + 0x370, 3); cui_wr32(menu + 0x374, 2); cui_wr32(menu + 0x28, 1); cui_wr32(JOBS + 2 * JOB_SIZE, 0x180); memcpy(g_mem + 0x180, "Warrior", 8);
        memset(top, 20, sizeof top); top[2] = 15; top[3] = 6; top[4] = 2; jobwork_set(0, 0, 3, top);
        memcpy(reach, g_mem + me(0) + M_REACH, sizeof reach); anyjob_note[0] = 0;
        int id = jobwork_cap(menu, keep);
        OK(id == 0 && cui_rd8(me(0) + M_REACH + 2) == 20 && cui_rd8(me(0) + M_REACH + 3) == 5 && cui_rd8(me(0) + M_REACH + 4) == 20 && cui_rd8(me(0) + M_REACH + 5) == 3 && cui_rd8(me(0) + M_REACH) == 3 && strstr(anyjob_note, "past level 15"),
           "a job at its top looks like 20 to the game's page, and the player is told");
        jobwork_uncap(id, keep); anyjob_note[0] = 0;
        OK(!memcmp(reach, g_mem + me(0) + M_REACH, sizeof reach) && jobwork_cap(menu, keep) == 0 && !anyjob_note[0] && anyjob_note_menu, ".. put back after the call, told once, on that page");
        jobwork_uncap(0, keep); cui_wr32(menu + 0x28, 0); jobwork_uncap(jobwork_cap(menu, keep), keep); OK(!strcmp(anyjob_note, "-") && !anyjob_note_menu, ".. the hand on a job that can still go up: the line goes"); anyjob_note[0] = 0;
        cui_wr32(menu + 0x24, 0); id = jobwork_cap(menu, keep); cui_wr32(menu + 0x24, 1); cui_wr32(menu + 0x40, 10); OK(id == -1 && jobwork_cap(menu, keep) == -1 && jobwork_cap(menu + 4, keep) == -1, ".. nor anything done in the other lists, at the question, on another page");
        cui_wr32(menu + 0x40, 1); jobwork_set(0, 0, 3, NULL); OK(jobwork_cap(menu, keep) == -1 && !memcmp(reach, g_mem + me(0) + M_REACH, sizeof reach), ".. nor without top levels");
    }
    jobwork_set(JP_STORY_2X, 0, 3, NULL);
    OK(jobwork_story_on() && jobwork_gift(0, 4) == 8 && jobwork_gift(5, 3) == 6 && jobwork_gift(12, 3) == 6 && jobwork_gift(0, 0) == 0, "Double points");
    g_n = 2; g_t[0] = 0; g_t[1] = 3; entry("Hello, 4 of you."); entry("Everyone receives 4 JP (Job Points)!"); entry("4 JP");
    jobwork_table(g_t, g_n, 2, 6);
    const char *t = jobwork_text(1, "Everyone receives 4 JP (Job Points)!");
    OK(t && !strcmp(t, "Everyone receives 8 JP (Job Points)!"), "the message tells the new number");
    t = jobwork_text(1, "<c2>\xef\xbc\x95JP");
    OK(t && !strcmp(t, "<c2>\xef\xbc\x91\xef\xbc\x90JP"), ".. in wide digits, and a tag's number stays");
    t = jobwork_text(1, "Nr5's party receives 4 JP (Job Points)!");
    OK(t && !strcmp(t, "Nr5's party receives 8 JP (Job Points)!"), ".. a digit in the hero's name stays");
    t = jobwork_text(1, "7\xef\xbc\x92\xe3\x81\xaf\n\xef\xbc\x95JP");
    OK(t && !strcmp(t, "7\xef\xbc\x92\xe3\x81\xaf\n\xef\xbc\x91\xef\xbc\x90JP"), ".. in wide digits too");
    OK(!jobwork_text(1, "none") && !jobwork_text(0, "Hello, 4 of you.") && !jobwork_text(2, "4 JP") && !jobwork_text(-1, "4") && !jobwork_text(9999, "4") && !jobwork_text(1, NULL),
       ".. every other message stays");
    int bad = 0;
    for (size_t cut = 0; cut <= g_n; cut++) { uint8_t *c = malloc(cut + 1); if (c) { memcpy(c, g_t, cut); jobwork_table(cut ? c : NULL, cut, 2, 6); bad += cut < g_n / 3 && jobwork_text(1, "4") != NULL; free(c); } }
    OK(!bad, "a cut-off story file");
    jobwork_table(g_t, g_n, 2, 6);
    jobwork_set(JP_STORY_STANDARD, 0, 3, NULL);
    OK(!jobwork_story_on() && jobwork_gift(0, 4) == 4 && !jobwork_text(1, "4 JP"), "Standard: the game's own");
    free(before);
    return g_fail;
}
