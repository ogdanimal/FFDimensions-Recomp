/* placebtn.h: buttons with a job in one place only. */
#include "placebtn.h"
#include "anyjob.h"
#include "font.h"
#include "gamerules.h"
#include "rewards.h"
#include "runtime.h"
#include "../host/remap.h"
#include "../host/settings.h"
#include <stdio.h>
#include <string.h>

#define BATTLE_COMBO_TICKS 3   /* 100 ms */

char placebtn_note[80];
int placebtn_page;
static int g_new[RM_COUNT], g_down[RM_COUNT], g_with[RM_COUNT];  /* new presses, held, the game button of the last press (-1 none) */

static int g_sprint, g_locked;  /* the sprint button is on; ticks a script has had the party since then */
static int g_walked;            /* its press came while walking, and it was not let go since: not so for a B pressed in a message or a menu (No, Back) */
static void sprint(int on) { if (on != g_sprint) rt_log("placebtn: sprint %s\n", on ? "on" : "off"); g_sprint = on; g_locked = 0; run_hold(RUN_WALK, on); }
static void one(int act, int with, int down) {
    if (act < 0) return;
    g_down[act] = down;
    if (down) { g_new[act]++; g_with[act] = with; }
    else if (act == RM_SPRINT) { g_walked = 0; sprint(0); }
}
static int here(int walk, int fight) { return (walk >= 0 && padui_scene() == 3 && rt_field_idle()) || (fight >= 0 && padui_scene() == 4); }
static int press(int src, int with, int walk, int fight, int down) {
    if (with == RM_MENU) return 0;  /* (it opens the settings, always) */
    if (down && with < 0 && (walk >= 0 || fight >= 0)) ctrlui_input(src);  /* (padui_button, which says so for the others, is not called) */
    one(walk, with, down);
    one(fight, with, down);
    return down && (with == RM_FF || with == RM_RUN) && here(walk, fight);
}
int placebtn_pad(int b, int down, int touch) {
    return press(KEYS_GAMEPAD, touch ? remap_default_action_of_pad(b) : remap_action_of_pad(b), remap_place_of_pad(b, 0, touch), remap_place_of_pad(b, 1, touch), down);
}
int placebtn_key(int sc, int down) { return press(KEYS_KEYBOARD, remap_action_of_key(sc), remap_place_of_key(sc, 0), remap_place_of_key(sc, 1), down); }
void placebtn_script(int pb, int down) {  /* the default buttons; not B, which opens the game's menu from a script as from the keyboard */
    if (pb == PB_X) { one(RM_MAP, pb, down); one(RM_AUTO, pb, down); }
    else if (pb == PB_Y) one(RM_NEXT, pb, down);
    else if (pb == PB_L) { one(RM_MINIMAP, pb, down); one(RM_ALL, pb, down); }
    else if (pb == PB_R) one(RM_ALL, pb, down);
}
/* In a battle L + R held = escape (padui.c battle_ctl). So a press on one of the two waits until the other will not join: let go, or BATTLE_COMBO_TICKS passed */
static int g_wait[2] = {-1, -1}, g_wait_for[2];  /* L, R: ticks since the press, -1 none; its action, 0 none */
static void alone(int *n, const int *lr, unsigned held) {
    for (int s = 0; s < 2; s++) if (lr[s]) { g_wait[s] = 0; g_wait_for[s] = 0; }
    for (int a = RM_NEXT; a <= RM_ALL; a++)
        if (n[a] && (g_with[a] == PB_L || g_with[a] == PB_R)) { const int s = g_with[a] == PB_R; g_wait[s] = 0; g_wait_for[s] = a; n[a] = 0; }
    const int on[2] = {(int)(held >> PB_L & 1), (int)(held >> PB_R & 1)};
    for (int s = 0; s < 2; s++) {
        if (g_wait[s] < 0) continue;
        if (on[1 - s]) g_wait[s] = -1;
        else if (!on[s] || g_wait[s] >= BATTLE_COMBO_TICKS) {
            if (g_wait_for[s]) n[g_wait_for[s]]++;
            if (g_wait_for[s] != RM_NEXT) placebtn_page = s ? 1 : -1;
            g_wait[s] = -1;
        }
        else g_wait[s]++;
    }
}
void placebtn_drop(void) {
    g_wait[0] = g_wait[1] = -1;
    memset(g_new, 0, sizeof g_new); memset(g_down, 0, sizeof g_down);
    g_walked = 0; sprint(0);
}

static void say(const char *t) { snprintf(placebtn_note, sizeof placebtn_note, "%s", t); rt_log("placebtn: %s\n", t); }
static void random_battles(void) {  /* Settings > Encounter rate: Off, and back to the rate that was set */
    if (game_rules_locked()) { say("Your Rift sets the random battles."); return; }
    settings_t *s = &g_settings;
    char r[12] = "", t[64];
    if (s->encounter_rate) { s->encounter_back = s->encounter_rate; s->encounter_rate = 0; }
    else s->encounter_rate = s->encounter_back > 0 ? s->encounter_back : 100;
    game_rules_apply();
    settings_save();
    if (s->encounter_rate && s->encounter_rate != 100) settings_rate_text(s->encounter_rate, r, sizeof r);
    snprintf(t, sizeof t, "Random battles: %s%s%s%s", s->encounter_rate ? "On" : "Off", *r ? " (" : "", r, *r ? ")" : "");
    say(t);
}
static void mini_map(void) {  /* the game's own switch: Config > Display minimap */
    const int v = padui_minimap_flip();
    if (v >= -1) say(v < 0 ? "The mini map is only on the world map." : v ? "Mini map: On" : "Mini map: Off");
}

int placebtn_tick(int *p, int field, int fight, unsigned held) {
    int n[RM_COUNT], map = 0;
    const int lr[2] = {p[PB_L], p[PB_R]};
    placebtn_page = 0;
    memcpy(n, g_new, sizeof n);
    memset(g_new, 0, sizeof g_new);
    for (int a = RM_BASE; a < RM_COUNT; a++) {
        const int now = a < RM_FIGHT ? field : fight;
        if (n[a] && now && g_with[a] >= 0 && g_with[a] < PB_COUNT) p[g_with[a]] = 0;
        if (!now) n[a] = 0;
    }
    const int battle = fight && padui_scene() == 4;
    if (battle) alone(n, lr, held); else g_wait[0] = g_wait[1] = -1;
    if (fight) { p[PB_X] = n[RM_ALL] > 0; p[PB_Y] = n[RM_AUTO] > 0; }
    if (battle) { p[PB_L] = n[RM_NEXT] > 0; p[PB_R] = 0; }
    if (g_sprint) {  /* a message, a menu, a battle or a scene ends it (a door does not: its script is short); below it goes on when the party can walk again */
        g_locked = field && rt_field_idle() ? 0 : g_locked + 1;
        if (!field || rt_field_shown() != 1 || g_locked > 30) sprint(0);
    }
    if (field && rt_field_idle()) {
        if (n[RM_SPRINT] && g_down[RM_SPRINT]) g_walked = 1;
        if (g_walked && !g_sprint && rt_field_shown() == 1) sprint(1);  /* also the one held through a message, a chest or a battle (owner 12-28) */
        if (n[RM_MINIMAP]) mini_map();
        if (n[RM_RANDOM]) random_battles();
        map = n[RM_MAP] > 0;
    }
    return map;
}

const char *placebtn_word(int k) {
    static const char *const w[][5] = {
        {"\u30c0\u30c3\u30b7\u30e5", "\u30df\u30cb\u30de\u30c3\u30d7", "\u30e9\u30f3\u30c0\u30e0\u30d0\u30c8\u30eb", "\u5358\u4f53/\u5168\u4f53", "\u6b21\u306e\u30ad\u30e3\u30e9"},  /* ja */
        {"Sprint", "Mini map", "Random battles", "One / all targets", "Next hero"},
        {"Courir", "Radar", "Combats al\u00e9atoires", "Une / toutes les cibles", "H\u00e9ros suivant"},
        {"\u51b2\u523a", "\u5c0f\u5730\u56fe", "\u968f\u673a\u6218\u6597", "\u5355\u4f53/\u5168\u4f53", "\u4e0b\u4e00\u540d\u89d2\u8272"},  /* zh-Hans */
        {"\u885d\u523a", "\u5c0f\u5730\u5716", "\u96a8\u6a5f\u6230\u9b25", "\u55ae\u9ad4/\u5168\u9ad4", "\u4e0b\u4e00\u540d\u89d2\u8272"},  /* zh-Hant */
        {"\ub2ec\ub9ac\uae30", "\ubbf8\ub2c8\ub9f5", "\ub79c\ub364 \uc804\ud22c", "\ud55c \uba85/\uc804\uccb4", "\ub2e4\uc74c \uce90\ub9ad\ud130"},  /* ko */
        {"Correr", "Minimapa", "Combates aleatorios", "Un / todos los objetivos", "Siguiente h\u00e9roe"},
    };
    const int l = font_language == 0 ? 0 : font_language == 2 ? 2 : font_language == 6 ? 3 : font_language == 7 ? 4 : font_language == 8 ? 5 : langpack_active() ? 6 : 1;
    return w[l][k];
}
