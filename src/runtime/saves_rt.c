/* 1.2.0 entry point of the shared save rules (saves.c): the generator's HOST_REPLACE of loadSaveFile 0x38123c. */
#include "runtime.h"
#include "saves.h"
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

int rt_host_replace(ctx_t *c, uint64_t off) {
    static int inside;
    if (off == 0x37baf0) { c->x[0] = (uint32_t)utf8_size((const uint8_t *)(uintptr_t)c->x[0]); return 1; }
    if (off == 0x37bb6c) { c->x[0] = utf8_char((const uint8_t *)(uintptr_t)c->x[0]); return 1; }
    if (off == 0x3dd804) return langpack_hook(c);
    if (off == 0x41a888) return menu_se_off((int)(uint32_t)c->x[1], c->x[30] >= IMG(0x3d292c) && c->x[30] < IMG(0x3d5944));  /* ReserveSE (rewards_core.c) */
    if (rewards_is_hook(off)) return rewards_hook(c, off);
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
