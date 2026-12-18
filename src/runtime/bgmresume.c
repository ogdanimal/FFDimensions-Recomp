/* bgmresume.c (issue #15, v0.6.1): after a battle the game asks for the area's song again and it starts from the top, so with frequent battles a
 * player only ever hears its first seconds. Here the song goes on from where it was heard last.
 *
 * The game's side (worker B's map, 12-17; docs/decomp/AUDIO.md): every song request is SoundCtrlClass::ReserveBGM(id), which restarts only when
 * id differs from the BGM playing (+0x54). A battle asks for its own song (InitBtl), the fanfare (BattleScaduleWin) and silence (EndBattle,
 * id 0), then a field script asks for the map's song again (opcode 0x35): a new request, from the top. Update calls Play(0, category, id) in
 * the same tick; Play stops channel 0's source, opens the file and streams its first seconds at once. The source keeps the stream position
 * (frames handed out so far; the reader is re-seeked to it before every Read) and wraps it at the loop end.
 *
 * What is done: when channel 0 is about to play something else, the song's heard position is noted (the source's position minus what the mixer
 * has not played yet, across the loop point). If that switch leads into a battle, or happens in one, the note is kept. When the same id is
 * asked for again, the new stream's position is set to it before its first Read (the engine glue), so the game's own streaming and looping go
 * on from there, and the mixer fades it in. Any other song after the battle starts as always and drops the note. A request for the id that is
 * playing (the chiptune switch in Config) never comes here as a switch. Nothing is stored in saves. */
#include "runtime.h"
#include "bgmresume.h"
#include <stdlib.h>
#include <string.h>

#define TICKS_S 30
static int g_on = 1, g_log = -1;
/* g_cand: the last switch on the field; at a battle's start it becomes g_alt (the battle song may start a moment before the battle flag);
 * g_rec: the first song replaced inside the battle. After the battle the one the game asks for is resumed: a map change shortly before a
 * battle makes g_alt the older map's song and g_rec the new one, a battle song started before the flag makes g_alt the area's song. */
static struct { int valid, id; int32_t pos; int tick; } g_cand, g_rec, g_alt, g_arm;
static int g_tick, g_battle, g_left = -1;
static int g_last_cur, g_wrapped;
static int32_t g_last_q;
#define LOG(...) do { if (g_log) rt_log(__VA_ARGS__); } while (0)

void bgmres_enable(int on) { g_on = on != 0; if (!g_on) g_cand.valid = g_rec.valid = g_alt.valid = g_arm.valid = 0; }

int32_t bgmres_take(int32_t total) {
    if (!g_arm.valid) return -1;
    g_arm.valid = 0;
    if (!g_on || g_arm.pos <= 0 || g_arm.pos >= total) return -1;
    rt_log("bgm: song %d goes on at frame %d of %d\n", g_arm.id, g_arm.pos, total);
    return g_arm.pos;
}
void bgmres_tick(const bgmres_tick_t *t) {
    if (g_log < 0) g_log = getenv("FFD_BGM_LOG") != NULL;
    g_tick++;
    g_arm.valid = 0;  /* an armed resume is for the Play of the tick it was armed in */
    if (t->cur != g_last_cur) g_wrapped = 0;
    else if (t->queued < g_last_q) g_wrapped = 1;  /* the source went back to the loop start */
    g_last_cur = t->cur; g_last_q = t->queued;
    if (!g_on) return;
    if (t->battle && !g_battle) {  /* a battle begins: the song replaced just before it is the one to come back to */
        g_rec.valid = g_alt.valid = 0;
        if (g_cand.valid && g_tick - g_cand.tick < 5 * TICKS_S) { g_alt = g_cand; LOG("bgm: battle; song %d, replaced just before it, was at frame %d\n", g_alt.id, g_alt.pos); }
        g_cand.valid = 0; g_left = -1;
    }
    if (!t->battle && g_battle) g_left = g_tick;
    g_battle = t->battle;
    if ((g_rec.valid || g_alt.valid) && !t->battle && g_left >= 0 && g_tick - g_left > 20 * TICKS_S) { g_rec.valid = g_alt.valid = 0; LOG("bgm: note dropped (no request after the battle)\n"); }
    if (!t->pending || (t->cat == 0 && t->id == t->cur)) return;
    /* channel 0 plays something else from this tick on: where the current song is heard now */
    int32_t at = -1;
    if (t->cur > 0 && t->total > 0) {
        at = t->queued - (t->backlog > 0 ? t->backlog : 0);
        if (at < t->loop_start && g_wrapped) at += t->total - t->loop_start;  /* still before the loop point */
        if (at < 0 || at >= t->total) at = 0;
    }
    LOG("bgm: channel 0 %d:%d replaces song %d (queued %d, not played %d, heard at %d; loop %d..%d), battle %d, tick %d\n", t->cat, t->id, t->cur, t->queued, t->backlog, at, t->loop_start, t->total, t->battle, g_tick);
    if (t->cat == 0 && t->id > 0 && !t->battle && ((g_rec.valid && t->id == g_rec.id) || (g_alt.valid && t->id == g_alt.id))) {  /* a song from before the battle, asked for again */
        g_arm = g_rec.valid && t->id == g_rec.id ? g_rec : g_alt; g_arm.valid = 1; g_rec.valid = g_alt.valid = 0;
        return;
    }
    if (t->battle) {  /* inside a battle: the first switch away from a song that was already playing when it began */
        if (!g_rec.valid && at >= 0) { g_rec.valid = 1; g_rec.id = t->cur; g_rec.pos = at; g_rec.tick = g_tick; LOG("bgm: in battle; song %d was at frame %d\n", t->cur, at); }
        return;
    }
    if ((g_rec.valid || g_alt.valid) && g_left >= 0 && t->cat == 0 && t->id > 0) { g_rec.valid = g_alt.valid = 0; LOG("bgm: another song (%d) after the battle, note dropped\n", t->id); }
    g_cand.valid = at >= 0; g_cand.id = t->cur; g_cand.pos = at; g_cand.tick = g_tick;
}
