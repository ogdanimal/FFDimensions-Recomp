/* bgm113.c: issue #15 on 1.1.3, the glue for runtime/bgmresume.c (the 1.2.0 twin is in runtime/oggahead.c; worker B's map, 12-17).
 * MtxSoundManager = GameClass + 0x165fc (GetSoundManager 0xba720): +4 sources (0x40 each: +0x1c position in frames, +0x24 the player object),
 * +0xc buffers (0x6c each; channel c uses buffer 2c + 1). SoundCtrlClass (r0 of Update 0xeede8) as 1.2.0: +0x1f channel 0 is played in this
 * Update, +0x24 its category, +0x30 its id, +0x54 the BGM id playing. MtxOggFileReader::Read 0x75ea6 (r0 = reader, position +0x1c). */
#include "g32.h"
#include "proto_game.h"
#include "../runtime/bgmresume.h"
#include <stdlib.h>
#include <string.h>

#define BUF_LOOP 0x24   /* buffer: loop start (12-17 probe: song 21 = 653720, its loop end 4241517 at +0x28 and +0x30, as 1.2.0) */
#define BUF_TOTAL 0x30  /* buffer: total frames (cut to the loop end) */
static gaddr game_class(void) { gaddr app = gld32(IMG32(0x28c808)); return app ? gld32(app) : 0; }
static int parts(gaddr *src, gaddr *b1) {
    gaddr gc = game_class(), mgr = gc ? gc + 0x165fc : 0;
    *src = mgr ? gld32(mgr + 4) : 0;
    gaddr bufs = mgr ? gld32(mgr + 0xc) : 0;
    *b1 = bufs ? bufs + 0x6c : 0;
    return *src && *b1;
}
static int hk_update(g32 *c, gaddr pc, void *u) {
    (void)pc; (void)u;
    gaddr s = c->r[0], src, b1;
    if (!s || !parts(&src, &b1)) return G32_HOOK_CONTINUE;
    bgmres_tick_t t = {gld32(game_class() + 0x166dc) == 4, (int)gld8(s + 0x1f), (int32_t)gld32(s + 0x24), (int32_t)gld32(s + 0x30), (int32_t)gld32(s + 0x54),
                       (int32_t)gld32(src + 0x1c), (int32_t)gld32(b1 + BUF_LOOP), (int32_t)gld32(b1 + BUF_TOTAL), audio_player_backlog(gld32(src + 0x24))};
    bgmres_tick(&t);
    return G32_HOOK_CONTINUE;
}
static int hk_read(g32 *c, gaddr pc, void *u) {  /* the song's first Read after Play: the source's position is 0 and the reader was just seeked to it */
    (void)pc; (void)u;
    gaddr r = c->r[0], src, b1;
    if (!r || !parts(&src, &b1) || gld32(src + 0x1c) != 0 || gld32(r + 0x1c) != 0) return G32_HOOK_CONTINUE;
    int32_t at = bgmres_take((int32_t)gld32(b1 + BUF_TOTAL));
    if (at > 0) {
        gst32(src + 0x1c, (uint32_t)at);
        gst32(r + 0x1c, (uint32_t)at);
        audio_player_fade_in(gld32(src + 0x24));
    }
    return G32_HOOK_CONTINUE;
}
void bgm113_init(void) {
    g32_hook_call(IMG32(0xeede9), hk_update, NULL, "SoundCtrlClass::Update (issue #15)");
    g32_hook_call(IMG32(0x75ea7), hk_read, NULL, "MtxOggFileReader::Read (issue #15)");
}
