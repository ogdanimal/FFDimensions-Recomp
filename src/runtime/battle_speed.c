/* Battle speed (owner 12-11): 1x / 1.5x / 2x / 3x / 4x in battles only, always on, on the fast-forward engine (src/runtime/ff.c).
 * The F1 row "Battle speed" and the settings key battle_speed (percent: 100 .. 400 by 50; 250 / 350 owner 12-20) are M's (settings.c / settings_ui.c);
 * settings_apply_enhancements calls rt_battle_speed_set(pct) at start and on every change. Both engines call rt_battle_speed_frame()
 * once per host frame before render (src/host/game.c game_render, src/v113/proto_game.c proto_render): a battle is GameClass+0x175f8
 * = 4 (padui_scene; set by the game in every look and every widescreen mode, unlike the enhance draw hooks), and ff.c speeds the clock
 * the game paces on by the percent then (times a held fast-forward, at most 4x). The sound keeps playing (only a held fast-forward
 * ducks it). At 100 % nothing changes: the clock offset stays untouched, so default runs are byte-identical to before. */
#include "battle_speed.h"

int padui_scene(void);
void rt_ff_battle(int pct);

int g_battle_speed_pct = 100;

void rt_battle_speed_set(int pct) { g_battle_speed_pct = pct >= 100 && pct <= 400 && pct % 50 == 0 ? pct : 100; }

void rt_battle_speed_frame(void) { rt_ff_battle(padui_scene() == 4 ? g_battle_speed_pct : 100); }
