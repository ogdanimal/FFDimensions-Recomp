/* Dimensional Job Fiesta, 1.1.3: the Job list shows only the run's jobs (1.2.0 twin: src/runtime/fourjob_hook.c). MenuClass::CreateJobList(menu,
 * MEMBER_STATUS *) 0xd3730, Thumb. The hook is always there; without a run it does nothing (fj_lock_mask). */
#include "g32.h"
#include "../runtime/edgeload.h"
#include "../runtime/overlay.h"
#include "proto_game.h"
#include "../runtime/anyjob.h"
#include "../runtime/fourjob.h"
#include "../runtime/jobart.h"
#include "../runtime/jobwork.h"
#include "../runtime/savelimit.h"
#include "../runtime/testhooks.h"
#include <stdio.h>
#include <string.h>

static int g_inside;
static int hk_jobfunc(g32 *c, gaddr pc, void *u) {  /* MenuClass::JobFunc(menu) 0xd6738 */
    (void)pc; (void)u;
    uint32_t menu = c->r[0];
    static int in_job;  /* (not g_inside: JobFunc makes a new list itself, L / R, and that one needs its hook) */
    if (in_job) return G32_HOOK_CONTINUE;
    if (!anyjob_switch(menu)) {
        uint8_t keep[JP_JOBS];
        const int hero = jobwork_cap(menu, keep);
        c->r[0] = menu;
        const int info = jobinfo_wanted();
        if (hero < 0 && !info) return G32_HOOK_CONTINUE;
        in_job = 1;
        c->r[0] = (uint32_t)g32_call(c, IMG32(0xd6739), 1, &menu);
        in_job = 0;
        if (hero >= 0) jobwork_uncap(hero, keep);
        if (info) jobinfo_done(menu);
        return G32_HOOK_RETURN;
    }
    c->r[0] = 0;
    return G32_HOOK_RETURN;
}
static int hk_menucmd(g32 *c, gaddr pc, void *u) {  /* GameClass::CreateMemberMenuCommand(gc, MEMBER_STATUS &) 0xc54c0: the Magic page */
    (void)pc; (void)u;
    uint8_t *mem = c->r[1] ? (uint8_t *)G2H(c->r[1]) : NULL;
    if (g_inside || !mem) return G32_HOOK_CONTINUE;
    anyjob_skills();
    if (!anyjob_menu_side(mem)) return G32_HOOK_CONTINUE;
    uint32_t a[2] = {c->r[0], c->r[1]};
    uint8_t side = mem[0x32];
    mem[0x32] = 3;
    g_inside = 1;
    c->r[0] = (uint32_t)g32_call(c, IMG32(0xc54c1), 2, a);
    g_inside = 0;
    mem[0x32] = side;
    return G32_HOOK_RETURN;
}
static int hk_joblist(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    if (g_inside || !c->r[1]) return G32_HOOK_CONTINUE;
    gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0;
    if (!gc) return G32_HOOK_CONTINUE;
    uint32_t a[2] = {c->r[0], c->r[1]};
    uint8_t *b = (uint8_t *)G2H(gc + 0x2059c), keep[3], *mem = (uint8_t *)G2H(a[1]), side = mem[0x32], use;
    anyjob_skills();
    memcpy(keep, b, 3);
    if (!anyjob_list(b, mem, &use)) return G32_HOOK_CONTINUE;
    mem[0x32] = use;
    g_inside = 1;
    c->r[0] = (uint32_t)g32_call(c, IMG32(0xd3731), 2, a);
    g_inside = 0;
    memcpy(b, keep, 3);
    mem[0x32] = side;
    static int lg = -1;
    if (lg < 0) lg = test_getenv("FFD_FJ_LOG") != NULL;
    if (lg) { char t[200]; fj_lock_text(t, sizeof t, (const uint8_t *)G2H(a[0]), mem, b); g32_log("%s\n", t); }
    return G32_HOOK_RETURN;
}
static int hk_charaimage(g32 *c, gaddr pc, void *u) {  /* GameClass::LoadCharaImage(gc, slot, image, palette, strip) 0xced58: jobart.h */
    (void)pc; (void)u;
    jobart_want((int)c->r[2], (int)c->r[3], (int)(gld32(c->r[13]) & 1));
    return G32_HOOK_CONTINUE;
}
void fourjob113_install(void) {
    ov_boot(edge_obb());  /* Dimensional Shuffle: before the engine opens its archive */
    g32_hook_call(IMG32(0xced59), hk_charaimage, NULL, "GameClass::LoadCharaImage (any job for either side)");
    g32_hook_call(IMG32(0xd3731), hk_joblist, NULL, "MenuClass::CreateJobList (Dimensional Job Fiesta)");
    g32_hook_call(IMG32(0xd6739), hk_jobfunc, NULL, "MenuClass::JobFunc (any job for either side)");
    g32_hook_call(IMG32(0xc54c1), hk_menucmd, NULL, "GameClass::CreateMemberMenuCommand (any job for either side)");
}
int fourjob113_menu_label(int id, const char *label, char *o, size_t n) {  /* 1.2.0 twin: rt_menu_label */
    const gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0;
    return gc && sl_on() && sl_menu_label(id, (int)gld32(gc + 0x190c0), label, o, n);
}
int fourjob113_state(folly_state_t *st) {  /* 1.2.0 twin: rt_fourjob_state; offsets as rewards113_helper */
    gaddr app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0;
    memset(st, 0, sizeof *st);
    st->chapter = -1;
    if (!gc) return 0;
    uint32_t sc = gld32(gc + 0x166dc);
    st->in_game = sc == 3 || sc == 4;
    if (st->in_game) st->chapter = (int)gld32(gc + 0x190c0);
    st->learned = (gld8(gc + 0x2059c) | gld8(gc + 0x2059d) << 8 | gld8(gc + 0x2059e) << 16) & 0xfffffu;
    for (uint32_t i = 0; i < 24; i++) {
        uint32_t id = gld32(gc + 0x204a0u + 4 * i);
        if (id >= 8) continue;
        gaddr m = gc + 0x19208u + 0x4c4u * id;
        st->used[id] = 1; st->side[id] = (uint8_t)gld8(m + 0x32); st->job[id] = (uint8_t)gld8(m + 0x34);
        memcpy(st->hero[id], G2H(m), 31);
    }
    gaddr jt = gld32(gc + 0x4888c);
    for (uint32_t j = 0; jt && j < 20 && (int)j < (int)gld32(gc + 0x48888); j++) {
        gaddr s = gld32(jt + 0x8cu * j);
        if (s) snprintf(st->jobname[j], sizeof st->jobname[j], "%s", gstr(s));
    }
    anyjob_rule_text(st);
    return 1;
}
