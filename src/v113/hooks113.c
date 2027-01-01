/* 1.1.3 guest hooks, P1 (docs/V113-PROTO.md "Plan: hook port"): observe-only probes, off unless FFD113_HOOKS lists them.
 *   FFD113_HOOKS=probe   log FieldClass::SetMapChange / SetMapChangeLoad / SetNextMode / LoadMap / BattleClass::InitAppearEnemy / LoadFormation (this - GameClass, args)
 *                        and count GameClass::Rand calls (report at exit)
 *   FFD113_HOOKS=decide  call hooks that always continue on Rand + GetStringWidth (decidehot: + DrawImageEx): step-once test and cost
 *   FFD113_HOOKS=saveprobe  log loadSaveFile arguments
 *   FFD113_HOOKS=hot     count calls of two per-draw functions (DrawImageEx, GetStringWidth): the cost of an observe hook
 * Addresses: docs/decomp/v113-hookmap.tsv (1.1.3 vaddr, Thumb bit set). Nothing here changes guest state. */
#include "../runtime/jobwork.h"
#include "g32.h"
#include "../runtime/saves.h"
#include "../runtime/savelimit.h"
#include "../runtime/mapnow.h"
#include "../runtime/mapseen.h"
#include "../runtime/textsafe.h"
#include "../runtime/fixedrand.h"
#include "../runtime/jobart.h"
#include "../runtime/pixpack.h"

#include <stdlib.h>
#include <string.h>
#include "testhooks.h"  /* test_getenv: compiled out of release builds (Fable 6.3) */

static gaddr game_class(void) {  /* GameClass = *(*g_myApplet), g_myApplet at 1.1.3 vaddr 0x28c808 */
    gaddr app = gld32(IMG32(0x28c808));
    return app ? gld32(app) : 0;
}

static void log_this_args(g32 *c, gaddr pc, void *user) {
    int nargs = (int)(intptr_t)user;
    gaddr gc = game_class();
    g32_log("[hook] %s frame %llu: this %#x (GameClass+%#x)", g32_hook_name(pc), (unsigned long long)g32_clock_frame, c->r[0],
            gc ? c->r[0] - gc : 0);
    for (int i = 1; i < nargs; i++) g32_log(" a%d %d", i, (int32_t)g32_arg(c, i));
    extern uint64_t g32_rand_calls;
    g32_log(" lrand48 %llu\n", (unsigned long long)g32_rand_calls);
}

static void count_only(g32 *c, gaddr pc, void *user) { (void)c; (void)pc; (void)user; }
static int call_continue(g32 *c, gaddr pc, void *user) { (void)c; (void)pc; (void)user; return G32_HOOK_CONTINUE; }

static const char *pstr(uint32_t a) {  /* a printable guest C string or "?" */
    if (a < G_IMAGE_BASE || a >= 0xf0000000u) return "?";
    const char *s = (const char *)G2H(a);
    for (int i = 0; i < 64 && s[i]; i++) if (s[i] < 32 || s[i] > 126) return "?";
    return s;
}
static int save_probe(g32 *c, gaddr pc, void *user) {
    (void)pc; (void)user;
    g32_log("[hook] loadSaveFile frame %llu: r0 %#x '%s' r1 %#x '%s' r2 %#x lr %#x\n", (unsigned long long)g32_clock_frame, c->r[0],
            pstr(c->r[0]), c->r[1], pstr(c->r[1]), c->r[2], c->r[14]);
    return G32_HOOK_CONTINUE;
}

/* Graphics B: FieldClass::LoadChipImage(int,int,int) 0xa81c8 (Thumb 0xa81c9) loads the two map tile sheets. The hook runs the body as a
 * nested guest call with g_in_chip set; the glCompressedTexImage2D shim tags the upload (gl1_mark_next_upload_map). Thumb-1 code has
 * no fp chain, so 1.2.0's frame walk (imports_gl.c in_load_chip_image) cannot be used. */
int g_in_chip;
static int hk_loadchip(g32 *c, gaddr pc, void *user) {
    (void)user;
    if (g_in_chip) return G32_HOOK_CONTINUE;  /* the game's own body, called below */
    uint32_t a[4] = {c->r[0], c->r[1], c->r[2], c->r[3]};
    /* owner 12-18 (v30 Variants, 1.2.0 enhance.c 0x3bb5e0): the map whose sheets load, for a custom variant; a variant coming or going
     * forces the reload (the body skips a sheet already in the slot: FieldClass +0xbdc8 + 16 slot) */
    static int var_in[2];
    gaddr f = c->r[0], app = gld32(IMG32(0x28c808)), gc = app ? gld32(app) : 0;
    int slot = (int)c->r[1], sc = gc ? (int)gld32(gc + 0x190c0) : -1, map = (int)gld32(f + 0xbf00), want = 0;
    if (slot >= 0 && slot <= 1) {
        want = pixpack_variant(sc, map, slot, (int)c->r[2], (int)c->r[3]);
        if (want || var_in[slot]) gst32(f + 0xbdc8 + 16u * (gaddr)slot, (uint32_t)-2);
        pixpack_chip_hint(sc, map, slot);
    }
    g_in_chip = 1;
    uint32_t r = (uint32_t)g32_call(c, pc | 1u, 4, a);
    g_in_chip = 0;
    if (slot >= 0 && slot <= 1) { pixpack_chip_hint(-1, -1, -1); var_in[slot] = want; }
    c->r[0] = r;
    return G32_HOOK_RETURN;
}
/* Pixel mode (pixpack.c): MtxTexture::LoadTextureFromICPFile(char const*, MtxFileManager*) 0x7b384 (Thumb 0x7b385; B106: r0 the texture,
 * r1 the file name, r2 the file manager) runs nested with the name as the upload tag; the glCompressedTexImage2D shim takes it */
int g_in_icp;
static int hk_icpfile(g32 *c, gaddr pc, void *user) {
    (void)user;
    if (g_in_icp) return G32_HOOK_CONTINUE;  /* W 12-20: on or off (the upload is noted for a live Pixel mode, pixpack_note) */
    uint32_t a[3] = {c->r[0], c->r[1], c->r[2]};
    pixpack_tag(c->r[1] ? (const char *)G2H(c->r[1]) : NULL);
    char pair[64];
    if (c->r[1] && jobart_open((char *)G2H(c->r[1]), pair)) pixpack_tag(pair);  /* jobart.h */
    g_in_icp = 1;
    uint32_t r = (uint32_t)g32_call(c, pc | 1u, 3, a);
    g_in_icp = 0;
    pixpack_untag();
    int w, h;
    if (pixpack_override(&w, &h) && a[0]) { gst32(a[0] + 0x38, (uint32_t)w); gst32(a[0] + 0x3c, (uint32_t)h); }  /* B106: as 1.2.0's offsets */
    c->r[0] = r;
    return G32_HOOK_RETURN;
}
void chip113_install(void) {
    g32_hook_call(IMG32(0x7b385), hk_icpfile, NULL, "MtxTexture::LoadTextureFromICPFile (pixel mode)");
    if (test_getenv("FFD_NO_CHIPHOOK")) return;
    g32_hook_call(IMG32(0xa81c9), hk_loadchip, NULL, "FieldClass::LoadChipImage");
}

/* FFD113_HOOKS=pos (TEST): log the controlled character's tile when it changes (FieldClass::MoveCharaControl(int*), r1 = chara, ints
 * [3] x [4] y, as 1.2.0 hooks.c player_pos) and the first BattleMenuMain call of each battle (first command menu) with the clock frame */
static void log_player(g32 *c, gaddr pc, void *user) {
    (void)pc; (void)user;
    static int lx = -1, ly = -1;
    int x = (int)gld32(c->r[1] + 12), y = (int)gld32(c->r[1] + 16);
    if (x != lx || y != ly) { g32_log("[pos] frame %llu player (%d, %d)\n", (unsigned long long)g32_clock_frame, x, y); lx = x; ly = y; }
}
static void log_menu(g32 *c, gaddr pc, void *user) {
    (void)c; (void)pc; (void)user;
    static uint64_t last = 0;
    if (!last || g32_clock_frame > last + 120) g32_log("[pos] frame %llu BattleMenuMain\n", (unsigned long long)g32_clock_frame);
    last = g32_clock_frame;
}

/* --force-back FRAME (test only, as 1.2.0 game.c force_rand): the two Rand(256) of the battle start roll return 255 = back attack. Call hook at
 * GameClass::Rand entry (r1 = n); replaces the result (G32_HOOK_RETURN). Off unless the option is given. */
extern int g_force_back_from;
static int fb_done;
static int force_back_hook(g32 *c, gaddr pc, void *user) {
    (void)pc; (void)user;
    if (g32_clock_frame < (uint64_t)g_force_back_from || fb_done >= 2 || c->r[1] != 256) return G32_HOOK_CONTINUE;
    fb_done++;
    c->r[0] = 255; c->r[1] = 0;
    g32_log("force-back: Rand(256) -> 255 (%d of 2) at frame %llu\n", fb_done, (unsigned long long)g32_clock_frame);
    return G32_HOOK_RETURN;
}

/* FFD113_RAND_FIXED=1 (test only, src/runtime/fixedrand.h): every GameClass::Rand(n) (r1 = n) returns the shared fixed sequence, as
 * 1.2.0 FFD_RAND_FIXED. FFD_RAND_LOG=1 logs each call with its caller (lr). Off by default. */
static uint32_t rf_state = 1, rf_calls;
static int rand_fixed_hook(g32 *c, gaddr pc, void *user) {
    (void)pc; (void)user;
    uint32_t n = c->r[1], v = rt_rand_fixed_next(&rf_state, (int32_t)n);
    if (getenv("FFD_RAND_LOG"))
        g32_log("rand-fixed %u: Rand(%u) -> %u frame %llu lr %08x\n", ++rf_calls, n, v, (unsigned long long)g32_clock_frame, c->r[14]);
    c->r[0] = v; c->r[1] = 0;
    return G32_HOOK_RETURN;
}

void hooks113_install(void) {
    if (rt_rand_fixed_on("FFD113_RAND_FIXED")) {
        g32_hook_call(IMG32(0xca629), rand_fixed_hook, NULL, "GameClass::Rand(fixed)");
        g32_log("rand-fixed: on (GameClass::Rand = fixed LCG)\n");
    } else if (g_force_back_from >= 0) g32_hook_call(IMG32(0xca629), force_back_hook, NULL, "GameClass::Rand(force-back)");
    const char *h = getenv("FFD113_HOOKS");
    if (!h) return;
    if (strstr(h, "probe")) {
        g32_hook_observe(IMG32(0xa0cd1), log_this_args, (void *)(intptr_t)9, "FieldClass::SetMapChange");
        g32_hook_observe(IMG32(0xa1e63), log_this_args, (void *)(intptr_t)6, "FieldClass::SetMapChangeLoad");
        g32_hook_observe(IMG32(0x7de2d), log_this_args, (void *)(intptr_t)1, "BattleClass::InitAppearEnemy");
        g32_hook_observe(IMG32(0xca629), count_only, NULL, "GameClass::Rand");
        g32_hook_observe(IMG32(0xa1ee7), log_this_args, (void *)(intptr_t)2, "FieldClass::SetNextMode");
        g32_hook_observe(IMG32(0xa1f65), log_this_args, (void *)(intptr_t)6, "FieldClass::LoadMap");
        g32_hook_observe(IMG32(0x9d4e9), log_this_args, (void *)(intptr_t)2, "BattleClass::LoadFormation");
    }
    if (strstr(h, "pos")) {
        g32_hook_observe(IMG32(0xa5ab9), log_player, NULL, "FieldClass::MoveCharaControl");
        g32_hook_observe(IMG32(0x8bf91), log_menu, NULL, "BattleClass::BattleMenuMain");
    }
    if (strstr(h, "saveprobe")) g32_hook_call(IMG32(0x7cf4d), save_probe, NULL, "loadSaveFile(probe)");
    if (strstr(h, "decide")) {  /* call hooks that always continue: the step-once path and its cost */
        g32_hook_call(IMG32(0xca629), call_continue, NULL, "GameClass::Rand(decide)");
        g32_hook_call(IMG32(0x750c9), call_continue, NULL, "MtxGraphics3D::GetStringWidth(decide)");
        if (strstr(h, "decidehot")) g32_hook_call(IMG32(0x7451d), call_continue, NULL, "MtxGraphics3D::DrawImageEx(decide)");
    }
    if (strstr(h, "hot") && !strstr(h, "decidehot")) {
        g32_hook_observe(IMG32(0x7451d), count_only, NULL, "MtxGraphics3D::DrawImageEx");
        g32_hook_observe(IMG32(0x750c9), count_only, NULL, "MtxGraphics3D::GetStringWidth");
    }
}

/* 1.1.3 entry point of the shared save rules (src/runtime/saves.c; was saves113.c). loadSaveFile(const char *name) (0x7cf4c, Thumb) returns a
 * {buffer, size} struct through the hidden pointer in r0 (AAPCS: an 8-byte struct is returned in memory); r1 = name. A call hook that replaces
 * the function: the shared read check, the game's own body, then the shared post-load rules on the game's buffer. */
#define F_LOAD_SAVE_FILE 0x7cf4du
/* limited saving in a run: 1.2.0 twin saves_rt.c limit_hook (savelimit.h, saves.h). GameClass: FieldClass +0x32c08 (scenario loaded +0xc34c, map +0xbf00),
 * MenuClass +0x3204c, chapter +0x190c0, save screen's mode +0x48a60 */
static int g_limit_in;
static gaddr limit_gc(void) { gaddr app = gld32(IMG32(0x28c808)); return app ? gld32(app) : 0; }
static uint32_t limit_again(g32 *c, gaddr pc, int n) {
    const uint32_t a[3] = {c->r[0], c->r[1], c->r[2]};
    g_limit_in = 1;
    const uint32_t ret = g32_call(c, pc | 1u, n, a);
    g_limit_in = 0;
    return ret;
}
#define LIMIT_IN() do { (void)pc; (void)u; if (g_limit_in || !sl_on()) return G32_HOOK_CONTINUE; } while (0)
static int g_map_own;  /* the last SaveSuspendData was the map's own, not a Quick Save */
static int limit_suspend(g32 *c, gaddr pc, void *u) {  /* SaveSuspendData: from MenuClass::SuspendFunc = Quick Save, else FieldClass::MoveMainProcess = the map's own */
    const uint32_t lr = c->r[14] & ~1u;
    const int quick = lr >= IMG32(0xdb0f0) && lr < IMG32(0xdb2a4);
    if (!g_limit_in) g_map_own = !quick;
    LIMIT_IN();
    saves_suspend(quick);
    c->r[0] = limit_again(c, pc, 1);
    saves_suspended(quick, c->r[0] & 1);
    return G32_HOOK_RETURN;
}
static int save_data(g32 *c, gaddr pc, void *u) {  /* saveData(name, offset, bytes, length on the stack) from SaveSuspendData (0xcdf52) or SaveGameData (0xcb6da) */
    (void)pc; (void)u;
    const uint32_t lr = c->r[14] & ~1u;
    const int suspend = lr == IMG32(0xcdf56), own = suspend && g_map_own;
    if ((!suspend && lr != IMG32(0xcb6de)) || strcmp(gstr(c->r[1]), "save.bin")) return G32_HOOK_CONTINUE;
    const long at = (long)(int32_t)c->r[2];
    const void *bytes = G2H(c->r[3]);
    const uint32_t n = gld32(c->r[13]);
    mapseen_saved(bytes, n, own);  /* the visited maps of this save, in a file of their own (mapseen.h): written later, whatever becomes of the save */
    if (own) {  /* the map's own save: on a thread (saves.c). Its answer is not looked at */
        g_map_own = 0;
        if (!saves_map_save(at, bytes, n)) return G32_HOOK_CONTINUE;
        c->r[0] = 1;
    } else c->r[0] = (uint32_t)saves_hand_save(suspend, at, bytes, n);
    return G32_HOOK_RETURN;
}
static void seen_loaded(g32 *c, gaddr pc, void *u) { (void)pc; (void)u; jobwork_drop(); if (c->r[1]) mapseen_loaded(G2H(c->r[1])); }  /* GetGameData(bytes): a save is loaded */
static void seen_new(g32 *c, gaddr pc, void *u) { (void)c; (void)pc; (void)u; mapseen_new(); }  /* InitGameData */
static void jobs_new(g32 *c, gaddr pc, void *u) { (void)c; (void)pc; (void)u; jobwork_new_game(); }  /* ReadStartData */
static int jobs_gift(g32 *c, gaddr pc, void *u) { (void)pc; (void)u; c->r[2] = (uint32_t)jobwork_gift((int)c->r[1], (int)c->r[2]); return G32_HOOK_CONTINUE; }  /* AddJp(member, amount) */
static int limit_slot(g32 *c, gaddr pc, void *u) {  /* SaveGameData(slot) */
    LIMIT_IN();
    const gaddr gc = c->r[0];
    const int scn = (int)gld32(gc + 0x190c0), who = sl_who((int)gld32(gc + 0x48a60), (int)gld32(gc + 0x32c08 + 0xc34c), (int)gld32(gc + 0x32c08 + 0xbf00));
    if (!sl_may_save(who, scn)) { c->r[0] = 0; return G32_HOOK_RETURN; }
    const uint32_t ok = limit_again(c, pc, 2) & 1;
    if (ok) { saves_test_kill(6); sl_saved(who, scn); saves_test_kill(7); }
    g32_log("[save] limited: slot %s, who %d chapter %d, saves left: %d\n", ok ? "written" : "NOT WRITTEN", who, scn, sl_saves_left(scn));
    c->r[0] = ok;
    return G32_HOOK_RETURN;
}
static int limit_load(g32 *c, gaddr pc, void *u) {  /* LoadSuspendData */
    LIMIT_IN();
    saves_resume_load();
    c->r[0] = limit_again(c, pc, 1);
    saves_resume_loaded(c->r[0] & 1);
    return G32_HOOK_RETURN;
}
static int limit_resume(g32 *c, gaddr pc, void *u) { LIMIT_IN(); return (int)c->r[1] == 3 && saves_resume_ask() ? G32_HOOK_RETURN : G32_HOOK_CONTINUE; }  /* StartSaveScene(3) */
static int limit_lose(g32 *c, gaddr pc, void *u) {  /* BattleScaduleLose, step 0. Bit 1 = a loss goes on: the script sets it before the battle (SAVES.md) */
    LIMIT_IN();
    if (!gld32(c->r[0] + 0x63dc)) { if (gld32(c->r[0] + 0x737c) >> 1 & 1) saves_test_kill(10); else saves_over(SAVES_FALLEN); }
    return G32_HOOK_CONTINUE;
}
int any113_save;  /* "Save anywhere" (savelimit.h): 1 = one of the places that ask for the player's Save runs; DrawMainMenu: enhance113.c hk_dmm */
static int any_enabled(g32 *c, gaddr pc, void *u) {  /* IsSaveEnabled: yes, but not to the tents */
    (void)pc; (void)u;
    if (!any113_save || mapnow_flag(NULL, 0, -1, SL_RIDING)) return G32_HOOK_CONTINUE;
    c->r[0] = 1;
    return G32_HOOK_RETURN;
}
static int any_body(g32 *c, gaddr pc) {
    const uint32_t self = c->r[0];
    any113_save = 1;
    c->r[0] = (uint32_t)g32_call(c, pc | 1u, 1, &self);
    any113_save = 0;
    return G32_HOOK_RETURN;
}
static int limit_field(g32 *c, gaddr pc, void *u) {  /* IsSaveMenuEnabled / Visible: the field's own Save */
    if (any113_save) return G32_HOOK_CONTINUE;
    if (sl_anywhere()) return any_body(c, pc);
    LIMIT_IN();
    const gaddr gc = limit_gc();
    if (sl_may_save(SL_MENU, gc ? (int)gld32(gc + 0x190c0) : -1)) return G32_HOOK_CONTINUE;
    c->r[0] = 0;
    return G32_HOOK_RETURN;
}
uint32_t limit113_grey(gaddr menu) {  /* Quick Save (bit 9) and Save (bit 10) out of the menu's word; which: for limit113_ungrey */
    if (!sl_on()) return 0;
    const gaddr gc = limit_gc();
    const uint32_t off = (sl_may_quick() ? 0 : 1u << 9) | (sl_may_save(SL_MENU, gc ? (int)gld32(gc + 0x190c0) : -1) ? 0 : 1u << 10), had = gld32(menu + 0x1c) & off;
    if (had) gst32(menu + 0x1c, gld32(menu + 0x1c) & ~off);
    return had;
}
void limit113_ungrey(gaddr menu, uint32_t had) { if (had) gst32(menu + 0x1c, gld32(menu + 0x1c) | had); }
static int limit_menu(g32 *c, gaddr pc, void *u) {  /* MenuSelectFunc: grey for as long as this call; DrawMainMenu: enhance113.c hk_dmm */
    if (any113_save) return G32_HOOK_CONTINUE;
    if (sl_anywhere()) return any_body(c, pc);
    LIMIT_IN();
    const gaddr m = c->r[0];
    const uint32_t had = limit113_grey(m);
    if (!had) return G32_HOOK_CONTINUE;
    c->r[0] = limit_again(c, pc, 1);
    limit113_ungrey(m, had);
    return G32_HOOK_RETURN;
}
void limit113_tick(g32 *c) {  /* proto_game.c, before each frame, on the game's thread (the sound's Update runs on its
    own one: loading there frees the save's buffer twice). The window's answer is there: slot 16 is read again, the title's Resume page opens */
    const gaddr gc = saves_resume_go() ? limit_gc() : 0;
    if (!gc) return;
    g32_call(c, IMG32(0xcdfad), 2, (const uint32_t[]){gc, 15});
    g32_call(c, IMG32(0xc2935), 2, (const uint32_t[]){gc, 3});
}
static int load_save_file(g32 *c, gaddr pc, void *user) {
    static int inside;
    (void)user;
    if (inside) return G32_HOOK_CONTINUE;  /* the game's own body, called below */
    uint32_t ret = c->r[0], namep = c->r[1];
    const char *name = gstr(namep);
    char path[1300];
    snprintf(path, sizeof path, "%s/%s", jni32_files_dir(), name);  /* the game's own path: data dir + "/" + name */
    saves_load_check(path);
    uint32_t a[2] = {ret, namep};
    inside = 1;
    g32_call(c, pc | 1u, 2, a);
    inside = 0;
    uint32_t buf = gld32(ret), size = gld32(ret + 4);
    if (getenv("FFD113_SAVE_LOG")) g32_log("[save] loadSaveFile(%s): buffer %#x size %u\n", name, buf, size);
    saves_after_load(name, path, buf ? (uint8_t *)G2H(buf) : NULL, size);
    c->r[0] = ret;
    return G32_HOOK_RETURN;
}
/* the letters of a text (src/runtime/textsafe.h) */
static int hk_utf8_size(g32 *c, gaddr pc, void *user) {
    (void)pc; (void)user;
    c->r[0] = (uint32_t)utf8_size(c->r[0] ? (const uint8_t *)G2H(c->r[0]) : NULL);
    return G32_HOOK_RETURN;
}
static int hk_utf8_char(g32 *c, gaddr pc, void *user) {
    (void)pc; (void)user;
    c->r[0] = utf8_char(c->r[0] ? (const uint8_t *)G2H(c->r[0]) : NULL);
    return G32_HOOK_RETURN;
}
void saves113_install(void) {
    g32_hook_call(IMG32(F_LOAD_SAVE_FILE), load_save_file, NULL, "loadSaveFile");
    g32_hook_call(IMG32(0xcdec1), limit_suspend, NULL, "GameClass::SaveSuspendData");
    g32_hook_call(IMG32(0x9eda9), save_data, NULL, "GameClass::saveData");
    g32_hook_observe(IMG32(0xcd8b9), seen_loaded, NULL, "GameClass::GetGameData");
    g32_hook_observe(IMG32(0xc1675), seen_new, NULL, "GameClass::InitGameData");
    g32_hook_observe(IMG32(0xc1a01), jobs_new, NULL, "GameClass::ReadStartData");
    g32_hook_call(IMG32(0xc6589), jobs_gift, NULL, "GameClass::AddJp");
    g32_hook_call(IMG32(0xcb661), limit_slot, NULL, "GameClass::SaveGameData");
    g32_hook_call(IMG32(0xcb8cd), limit_load, NULL, "GameClass::LoadSuspendData");
    g32_hook_call(IMG32(0xc2935), limit_resume, NULL, "GameClass::StartSaveScene");
    g32_hook_call(IMG32(0x89519), limit_lose, NULL, "BattleClass::BattleScaduleLose");
    g32_hook_call(IMG32(0xb5bdd), any_enabled, NULL, "FieldClass::IsSaveEnabled");
    g32_hook_call(IMG32(0xb6041), limit_field, NULL, "FieldClass::IsSaveMenuEnabled");
    g32_hook_call(IMG32(0xb606d), limit_field, NULL, "FieldClass::IsSaveMenuVisible");
    g32_hook_call(IMG32(0xd612d), limit_menu, NULL, "MenuClass::MenuSelectFunc");
    g32_hook_call(IMG32(0x79b19), hk_utf8_size, NULL, "GetUTF8Size");
    g32_hook_call(IMG32(0x79b71), hk_utf8_char, NULL, "GetUTF8Char");
}
