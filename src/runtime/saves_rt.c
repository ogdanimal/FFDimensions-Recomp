/* 1.2.0 entry point of the shared save rules (saves.c): the generator's HOST_REPLACE of loadSaveFile 0x38123c. */
#include "runtime.h"
#include "saves.h"

#include <string.h>

const char *jni_files_dir(void);
int oggahead_hook(ctx_t *c, uint64_t off);
int rewards_is_hook(uint64_t off);
int rewards_hook(ctx_t *c, uint64_t off);  /* battle reward rates (rewards.c) */

int rt_host_replace(ctx_t *c, uint64_t off) {
    static int inside;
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
