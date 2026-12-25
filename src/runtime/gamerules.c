/* gamerules.h: one place for the rules, the run's or the player's. */
#include "gamerules.h"
#include "../host/settings.h"
#include "anyjob.h"
#include "battle_speed.h"
#include "rewards.h"
#include <stdio.h>
#include <string.h>

void rt_log(const char *fmt, ...);

static const int k_cap[3] = {99, 150, 255};

int game_rules_locked(void) { return fj_lock_on(); }
const game_rules_t *game_rules(void) {
    static game_rules_t r;
    const fj_settings_t *f = fj_lock_settings();
    const settings_t *s = &g_settings;
    if (f)
        r = (game_rules_t){.exp = (int)f->exp * 50, .gil = (int)f->gil * 50, .ap = (int)f->ap * 50, .encounters = (int)f->encounters * 50, .battle_speed = 100 + (int)f->speed * 50,
                           .difficulty = (int)f->difficulty, .follow = (int)f->follow, .level_cap = k_cap[f->levelcap], .always_run = (int)f->run, .invincible = (int)f->invincible,
                           .refill = (int)f->refill, .add_gil = (int)f->addgil, .any_job = (int)f->cross};
    else
        r = (game_rules_t){.exp = s->exp_rate, .gil = s->gil_rate, .ap = s->jp_rate, .encounters = s->encounter_rate, .battle_speed = s->battle_speed, .difficulty = s->difficulty, .follow = s->enemies_follow,
                           .level_cap = s->level_cap, .always_run = s->always_run, .invincible = s->invincible, .refill = 1, .add_gil = 1, .any_job = s->any_job};
    return &r;
}
void game_rules_apply(void) {
    const game_rules_t *r = game_rules();
    rewards_set(r->exp, r->gil, r->ap);
    encounter_set(r->encounters);
    invincible_set(r->invincible);
    difficulty_set(r->difficulty);
    follow_set(r->follow);
    levelcap_set(r->level_cap);
    run_always_set(r->always_run);
    rt_battle_speed_set(r->battle_speed);
    cheats_set(r->refill, r->add_gil);
    anyjob_set(r->any_job);
    /* once, and again when something changes: what the engine really has now */
    static char last[200];
    char t[200];
    snprintf(t, sizeof t, "exp %d gil %d ap %d encounters %d speed %d difficulty %d follow %d cap %d run %d invincible %d refill %d addgil %d anyjob %d", g_reward_pct[0], g_reward_pct[1], g_reward_pct[2],
             g_encounter_pct, g_battle_speed_pct, g_difficulty, follow_on(), g_level_cap, run_always(), g_invincible, g_cheat_refill, g_cheat_gil, anyjob_mode());
    if (strcmp(t, last)) { strcpy(last, t); rt_log("rules (%s): %s\n", game_rules_locked() ? "the run's" : "settings", t); }
}

static void add(char *o, size_t n, const char *t) {
    size_t k = strlen(o);
    if (k < n) snprintf(o + k, n - k, "%s%s", k ? ", " : "", t);
}
static void rate(char *o, size_t n, const char *name, unsigned halves, unsigned std) {
    char t[40];
    if (halves == std) return;
    if (!halves) snprintf(t, sizeof t, "%s off", name);
    else snprintf(t, sizeof t, halves & 1 ? "%s %u.5x" : "%s %ux", name, halves / 2);
    add(o, n, t);
}
void game_rules_text(const fj_settings_t *s, char *o, size_t n) {
    char t[80] = "";
    o[0] = 0;
    rate(o, n, "EXP", s->exp, 2);
    rate(o, n, "Gil", s->gil, 2);
    rate(o, n, "AP", s->ap, 2);
    rate(o, n, "encounters", s->encounters, 2);
    rate(o, n, "battle speed", s->speed + 2, 2);
    if (s->difficulty != 1) add(o, n, s->difficulty ? "difficulty Hard" : "difficulty Easy");
    if (s->follow) add(o, n, "enemies follow your level");
    if (s->levelcap) { snprintf(t, sizeof t, "level cap %d", k_cap[s->levelcap]); add(o, n, t); }
    if (s->run) add(o, n, "always sprint");
    if (s->invincible) add(o, n, "invincible");
    if (s->refill) add(o, n, "Refill allowed");
    if (s->addgil) add(o, n, "Add Gil allowed");
    if (!o[0]) snprintf(o, n, "standard.");
}
