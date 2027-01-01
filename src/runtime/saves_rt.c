/* 1.2.0 entry point of the shared save rules (saves.c): the generator's HOST_REPLACE of loadSaveFile 0x38123c. */
#include "dlgfaces.h"
#include "jobwork.h"
#include "runtime.h"
#include "saves.h"
#include "savelimit.h"
#include "mapnow.h"
#include "mapseen.h"
#include "rewards.h"
#include "jobtext.h"
#include "textsafe.h"

#include <stdlib.h>
#include <string.h>

const char *jni_files_dir(void);
int oggahead_hook(ctx_t *c, uint64_t off);
int rewards_is_hook(uint64_t off);
int rewards_hook(ctx_t *c, uint64_t off);  /* battle reward rates (rewards.c) */

/* GameClass::LoadMessageData_UTF8(this x0, buf x1, offset w2, language w3, strings per entry w4, languages w5; out x8): with a
 * language pack on, the table is read from a copy with its English column replaced (langpack.c); jobtext.c changes the texts of the job gifts. The copy lives until the next call (the
 * loader copies every string out before it returns). */
static int langpack_hook(ctx_t *c) {
    static uint8_t *prev;
    free(prev);
    prev = NULL;
    /* the story file (ReadStoryMessageData's call, 0x3e08d0: 2 strings an entry, 6 languages): the English speaker names, for the faces (dlgfaces.h) */
    if (c->x[1] && c->x[30] == IMG(0x3e08d4)) {
        /* the file's real length (ORCH 12-26: a cut-off file must not be read past its end): ReadStoryMessageData keeps the loaded bytes as
         * {pointer, length} at its [sp+0x18] ("stp x0, x1, [sp, #0x18]" after LoadFile, 0x3e0844; freed from there at 0x3e094c), and its sp is
         * ours here, at its callee's first instruction. Not that buffer: no names, so no faces, and the log says so */
        const uint64_t sp = c->sp, buf = *(uint64_t *)(uintptr_t)(sp + 0x18), len = *(uint32_t *)(uintptr_t)(sp + 0x20), off = (uint32_t)c->x[2];
        if (buf == c->x[1] && len > off && len <= ((uint64_t)64 << 20))
        {
            dlgfaces_table((const uint8_t *)(uintptr_t)(c->x[1] + off), (size_t)(len - off), (int)(int32_t)c->x[4], (int)(int32_t)c->x[5]);
            jobwork_table((const uint8_t *)(uintptr_t)(c->x[1] + off), (size_t)(len - off), (int)(int32_t)c->x[4], (int)(int32_t)c->x[5]);
        }
        else rt_log("dlgfaces: the story file's buffer is not where it is expected: no speaker names\n");
    }
    if (!text_patch_on() || !c->x[1]) return 0;
    size_t n = 0;
    uint8_t *t = text_patch((const uint8_t *)(uintptr_t)(c->x[1] + (uint32_t)c->x[2]), (size_t)64 << 20, (int)(int32_t)c->x[4],
                                (int)(int32_t)c->x[5], (int)(int32_t)c->x[3], &n);
    if (!t) return 0;
    prev = t;
    c->x[1] = (uint64_t)(uintptr_t)t;
    c->x[2] = 0;
    return 0;  /* the game's own loader, on the copy */
}

/* limited saving in a run (savelimit.h, saves.h). -1 = not one of these places; 1.1.3: hooks113.c */
#define U32(a) (*(uint32_t *)(uintptr_t)(a))
static int again(ctx_t *c, uint64_t off) {  /* the game's own body from its hook; its x0 */
    const uint64_t lr = c->x[30];
    call_indirect(c, IMG(off));
    c->x[30] = lr;
    return (int)(uint32_t)c->x[0];
}
static int g_map_own;  /* the last SaveSuspendData was the map's own, not a Quick Save */
static int limit_hook(ctx_t *c, uint64_t off) {
    static int in, any;
    if (off == 0x3cfbfc) { if (!any || mapnow_flag(NULL, 0, -1, SL_RIDING)) return 0; c->x[0] = 1; return 1; }  /* IsSaveEnabled, for "Save anywhere": yes, but not to the tents (savelimit.h) */
    if (sl_anywhere() && !any && (off == 0x3fc4e8 || off == 0x409e80 || off == 0x3d05fc || off == 0x3d0624)) { any = 1; again(c, off); any = 0; return 1; }
    const int mine = off == 0x3f1c8c || off == 0x3eddd4 || off == 0x3ee190 || off == 0x3e1680 || off == 0x3fc4e8 || off == 0x409e80 || off == 0x3d05fc || off == 0x3d0624 || off == 0x391168;
    if (!mine) return -1;
    const int quick = off == 0x3f1c8c && c->x[30] >= IMG(0x401968) && c->x[30] < IMG(0x401b70);
    if (off == 0x3f1c8c && !in) g_map_own = !quick;
    if (in || !sl_on()) return 0;
    const uint64_t self = c->x[0], app = *(uint64_t *)(uintptr_t)IMG(0x465268), gc = app ? *(uint64_t *)(uintptr_t)app : 0;
    const int scn = gc ? (int)U32(gc + 0x19fe0) : -1;
    if (off == 0x3f1c8c) {  /* SaveSuspendData: from MenuClass::SuspendFunc = Quick Save, else FieldClass::MoveMainProcess = the map's own */
        in = 1; saves_suspend(quick);
        const int ok = again(c, off) & 1;
        saves_suspended(quick, ok); in = 0;
        return 1;
    }
    if (off == 0x3eddd4) {  /* SaveGameData(slot) */
        const int who = sl_who((int)U32(self + 0x4e0d0), (int)U32(self + 0x350d0 + 0xe464), (int)U32(self + 0x350d0 + 0xdc10));
        if (!sl_may_save(who, scn)) { c->x[0] = 0; return 1; }  /* (the menu does not offer it) */
        in = 1;
        const int ok = again(c, off) & 1;
        in = 0;
        if (ok) { saves_test_kill(6); sl_saved(who, scn); saves_test_kill(7); }
        rt_log("[save] limited: slot %s, who %d chapter %d, saves left: %d\n", ok ? "written" : "NOT WRITTEN", who, scn, sl_saves_left(scn));
        return 1;
    }
    if (off == 0x3ee190) { in = 1; saves_resume_load(); saves_resume_loaded(again(c, off) & 1); in = 0; return 1; }  /* LoadSuspendData */
    if (off == 0x3e1680) return (int)c->x[1] == 3 && saves_resume_ask();  /* StartSaveScene(3): the title's Resume */
    if (off == 0x391168) {  /* BattleScaduleLose, step 0. Bit 1 = a loss goes on: the script sets it before the battle (SAVES.md) */
        if (!U32(self + 0x6e00)) { if (U32(self + 0x7dd4) >> 1 & 1) saves_test_kill(10); else saves_over(SAVES_FALLEN); }
        return 0;
    }
    if (off == 0x3d05fc || off == 0x3d0624) { if (sl_may_save(SL_MENU, scn)) return 0; c->x[0] = 0; return 1; }  /* IsSaveMenuEnabled / Visible: the field's own Save */
    /* MenuSelectFunc, DrawMainMenu: bit i + 1 of the menu's word is entry i, 8 Quick Save, 9 Save: grey for as long as this call. Not IsSaveEnabled: tents ask it too */
    const uint32_t off_bits = (sl_may_quick() ? 0 : 1u << 9) | (sl_may_save(SL_MENU, scn) ? 0 : 1u << 10), had = U32(self + 0x1c) & off_bits;
    if (!had) return 0;
    U32(self + 0x1c) &= ~off_bits;
    in = 1; again(c, off); in = 0;
    U32(self + 0x1c) |= had;
    return 1;
}

int rt_host_replace(ctx_t *c, uint64_t off) {
    static int inside;
    if (off == 0x37baf0) { c->x[0] = (uint32_t)utf8_size((const uint8_t *)(uintptr_t)c->x[0]); return 1; }
    if (off == 0x37bb6c) { c->x[0] = utf8_char((const uint8_t *)(uintptr_t)c->x[0]); return 1; }
    if (off == 0x3dd804) return langpack_hook(c);
    if (off == 0x41a888 && c->x[30] == IMG(0x3f5e88) && (uint32_t)c->x[1] == 1 && padui_hero_tap()) return 1;  /* the list's own click (JobsMenuItemListControl::TouchUp): our A is a tap there */
    if (off == 0x41a888) return menu_se_off((int)(uint32_t)c->x[1], c->x[30] >= IMG(0x3d292c) && c->x[30] < IMG(0x3d5944));  /* ReserveSE (rewards_core.c) */
    if (off == 0x3f149c) { jobwork_drop(); if (c->x[1]) mapseen_loaded((const uint8_t *)(uintptr_t)c->x[1]); return 0; }  /* GetGameData(bytes): a save is loaded */
    if (off == 0x3dfc50) { mapseen_new(); return 0; }  /* InitGameData */
    if (off == 0x3dffac) { jobwork_new_game(); return 0; }  /* ReadStartData */
    if (off == 0x3e7024) { c->x[2] = (uint64_t)(uint32_t)jobwork_gift((int)(int32_t)c->x[1], (int)(int32_t)c->x[2]); return 0; }  /* AddJp(member, amount) */
    if (rewards_is_hook(off)) return rewards_hook(c, off);
    { int done = limit_hook(c, off); if (done >= 0) return done; }
    if (off == 0x3ad700) {  /* saveData(name, offset, bytes, length) from SaveSuspendData (0x3f1d70) or SaveGameData (0x3ede74) */
        const int suspend = c->x[30] == IMG(0x3f1d74), own = suspend && g_map_own;
        if ((!suspend && c->x[30] != IMG(0x3ede78)) || strcmp((const char *)(uintptr_t)c->x[1], "save.bin")) return 0;
        const long at = (long)(int32_t)c->x[2];
        const void *bytes = (const void *)(uintptr_t)c->x[3];
        const size_t n = (size_t)(uint32_t)c->x[4];
        mapseen_saved(bytes, n, own);  /* the visited maps of this save, in a file of their own (mapseen.h): written later, whatever becomes of the save */
        if (own) {  /* the map's own save: on a thread (saves.c). Its answer is not looked at */
            g_map_own = 0;
            if (!saves_map_save(at, bytes, n)) return 0;
            c->x[0] = 1;
        } else c->x[0] = (uint64_t)saves_hand_save(suspend, at, bytes, n);
        return 1;
    }
    if (off != 0x38123c) return oggahead_hook(c, off);  /* the BGM decode-ahead's hooks (oggahead.c) */
    if (inside) return 0;
    const char *name = (const char *)(uintptr_t)c->x[0];
    char path[1300];
    snprintf(path, sizeof path, "%s/%s", jni_files_dir(), name);  /* the game's own path: data dir + "/" + name */
    saves_load_check(path);
    inside = 1;
    uint64_t lr = c->x[30];
    call_indirect(c, IMG(0x38123c));  /* the game's own body */
    c->x[30] = lr;
    inside = 0;
    saves_after_load(name, path, (uint8_t *)(uintptr_t)c->x[0], (uint32_t)c->x[1]);
    return 1;
}
