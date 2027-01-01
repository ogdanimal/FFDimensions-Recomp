/* Dimensional Job Fiesta, 1.2.0: the Job list shows only the run's jobs (docs/decomp/FIESTA-SPEC-B151.md 1.2 on the decomp branch), and any job for either side
 * (anyjob.h). The generator emits `if (g_fj_on && rt_fourjob(c, off)) return;` at the entry of CreateJobList, JobFunc and CreateMemberMenuCommand (FOURJOB_HOOKS). Its own flag, not g_enh_on: the lock
 * works with every enhancement off. */
#include "runtime.h"
#include "anyjob.h"
#include "fourjob.h"
#include "jobart.h"
#include "jobwork.h"
#include "savelimit.h"
#include "pixpack.h"
#include "testhooks.h"
#include <stdio.h>
#include <string.h>

int g_fj_on;
int rt_fourjob_set(const fj_settings_t *s) { int r = fj_lock_set(s); g_fj_on = r == 1; return r; }  /* (anyjob_set turns it on for the cheat too) */

int rt_fourjob(ctx_t *c, uint64_t off) {
    static int inside, in_job;  /* two: JobFunc makes a new list itself (L / R), and that one needs its hook */
    if (off == 0x3fcc5c) {  /* JobFunc(menu) */
        if (in_job) return 0;
        uint64_t lr = c->x[30], menu = c->x[0];
        int r = anyjob_switch(menu);
        uint8_t keep[JP_JOBS];
        const int hero = r ? -1 : jobwork_cap(menu, keep), info = !r && jobinfo_wanted();
        if (hero >= 0 || info) {
            c->x[0] = menu;
            in_job = 1;
            call_indirect(c, IMG(off));
            in_job = 0;
            if (hero >= 0) jobwork_uncap(hero, keep);
            if (info) jobinfo_done(menu);
            c->x[30] = lr;
            return 1;
        }
        c->x[30] = lr;
        c->x[0] = r ? 0 : menu;
        return r;
    }
    if (inside || !c->x[1]) return 0;
    uint64_t app = *(uint64_t *)(uintptr_t)IMG(0x465268), gc = app ? *(uint64_t *)(uintptr_t)app : 0, lr = c->x[30];
    if (!gc) return 0;
    uint8_t *b = (uint8_t *)(uintptr_t)(gc + 0x21524), keep[3], *mem = (uint8_t *)(uintptr_t)c->x[1], side = mem[0x32], use;
    if (off == 0x3e51ac) {  /* CreateMemberMenuCommand(gc, MEMBER_STATUS &) */
        anyjob_skills();
        if (!anyjob_menu_side(mem)) return 0;
        mem[0x32] = 3;
        inside = 1;
        call_indirect(c, IMG(off));
        inside = 0;
        c->x[30] = lr;
        mem[0x32] = side;
        return 1;
    }
    anyjob_skills();  /* CreateJobList(menu, MEMBER_STATUS *) */
    memcpy(keep, b, 3);
    if (!anyjob_list(b, mem, &use)) return 0;
    const uint8_t *menu = (const uint8_t *)(uintptr_t)c->x[0];
    mem[0x32] = use;
    inside = 1;
    call_indirect(c, IMG(off));
    inside = 0;
    c->x[30] = lr;
    memcpy(b, keep, 3);
    mem[0x32] = side;
    static int lg = -1;
    if (lg < 0) lg = test_getenv("FFD_FJ_LOG") != NULL;
    if (lg) { char t[200]; fj_lock_text(t, sizeof t, menu, mem, b); rt_log("%s\n", t); }
    return 1;
}

void rt_jobart(ctx_t *c, uint64_t off) {  /* jobart.h: JOBART_HOOKS */
    char pair[64];
    if (off == 0x3f3544) jobart_want((int)c->x[2], (int)c->x[3], (int)(c->x[4] & 1));
    else if (jobart_open((char *)(uintptr_t)c->x[1], pair)) pixpack_tag(pair);
}
static int32_t rd(uint64_t a) { int32_t v; memcpy(&v, (const void *)(uintptr_t)a, 4); return v; }
int rt_menu_label(int id, const char *label, char *o, size_t n) {  /* textfit.c: what is left of the saves, on the game's main menu (savelimit.h) */
    const uint64_t app = *(uint64_t *)(uintptr_t)IMG(0x465268), gc = app ? *(uint64_t *)(uintptr_t)app : 0;
    return gc && sl_on() && sl_menu_label(id, rd(gc + 0x19fe0), label, o, n);
}
int rt_fourjob_state(folly_state_t *st) {  /* scene 3 field, 4 battle; the three party lists GC+0x21428 (as rewards_helper), records GC+0x1a180 */
    uint64_t app = *(uint64_t *)(uintptr_t)IMG(0x465268), gc = app ? *(uint64_t *)(uintptr_t)app : 0;
    memset(st, 0, sizeof *st);
    st->chapter = -1;
    if (!gc) return 0;
    st->in_game = rd(gc + 0x175f8) == 3 || rd(gc + 0x175f8) == 4;
    if (st->in_game) st->chapter = rd(gc + 0x19fe0);
    st->learned = (uint32_t)rd(gc + 0x21524) & 0xfffffu;
    for (uint32_t i = 0; i < 24; i++) {
        int id = rd(gc + 0x21428 + 4 * i);
        if (id < 0 || id >= 8) continue;
        const uint8_t *m = (const uint8_t *)(uintptr_t)(gc + 0x1a180 + (uint64_t)id * 0x4c4);
        st->used[id] = 1; st->side[id] = m[0x32]; st->job[id] = m[0x34];
        memcpy(st->hero[id], m, 31);  /* the record starts with the name */
    }
    uint64_t jt = *(uint64_t *)(uintptr_t)(gc + 0x4ddd0);  /* the job table: count +0x4ddc8, 0x98 each, the name's pointer first */
    for (int j = 0; jt && j < 20 && j < rd(gc + 0x4ddc8); j++) {
        const char *s = (const char *)(uintptr_t)*(uint64_t *)(uintptr_t)(jt + 0x98u * (uint64_t)j);
        if (s) snprintf(st->jobname[j], sizeof st->jobname[j], "%s", s);
    }
    anyjob_rule_text(st);
    return 1;
}
