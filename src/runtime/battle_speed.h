/* Battle speed in percent (100 = the original): src/runtime/battle_speed.c (the effect runs on src/runtime/ff.c). */
#pragma once
extern int g_battle_speed_pct;
void rt_battle_speed_set(int pct);
void rt_battle_speed_frame(void);  /* once per host frame, before render: in a battle the game clock runs at the chosen speed */
