/* The buttons of one place (src/host/remap.c, owner 12-28): what an old settings.ini gets, and what a change on the Remap page moves. Without the game:
 *   cc -Isrc/runtime -I<SDL3 include> -I<a folder with build/gen, two levels down> tools/win/remap-places-test.c src/host/remap.c -o /tmp/rp && /tmp/rp */
#include "../../src/host/remap.h"
#include "../../src/host/overlay.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>
static int bad;
static const char *kn(int s) { return s == SDL_SCANCODE_C ? "C" : s == SDL_SCANCODE_V ? "V" : s == SDL_SCANCODE_Q ? "Q" : s == SDL_SCANCODE_R ? "R" : s == SDL_SCANCODE_M ? "M" : s == SDL_SCANCODE_E ? "E" : s == SDL_SCANCODE_TAB ? "Tab" : s ? "?" : ""; }
static int kf(const char *n) { static const int k[] = {SDL_SCANCODE_C, SDL_SCANCODE_V, SDL_SCANCODE_Q, SDL_SCANCODE_R, SDL_SCANCODE_M, SDL_SCANCODE_TAB, SDL_SCANCODE_E}; for (int i = 0; i < 7; i++) if (!strcmp(kn(k[i]), n)) return k[i]; return 0; }
static void is(const char *what, const char *want) {  /* map sprint mini random | auto next all, pad then keys; a second one after a comma */
    char t[200] = "";
    for (int a = RM_BASE; a < RM_COUNT; a++) { const char *n = remap_pad_name(remap_pad[a]), *m = remap_pad_name(remap_pad2[a]); snprintf(t + strlen(t), sizeof t - strlen(t), "%s%s%s%s", a > RM_BASE ? " " : "", *n ? n : "-", *m ? "," : "", m); }
    snprintf(t + strlen(t), sizeof t - strlen(t), " /");
    for (int a = RM_BASE; a < RM_COUNT; a++) snprintf(t + strlen(t), sizeof t - strlen(t), " %s%s%s", remap_key[a][0] ? kn(remap_key[a][0]) : "-", remap_key[a][1] ? "," : "", remap_key[a][1] ? kn(remap_key[a][1]) : "");
    const int ok = !strcmp(t, want);
    printf("%s %s: %s\n", ok ? "PASS" : "FAIL", what, t);
    if (!ok) { printf("     expected: %s\n", want); bad = 1; }
}
static void file(const char *lines) {
    char b[400], *s = b; snprintf(b, sizeof b, "%s", lines); remap_defaults();
    for (char *l; (l = strsep(&s, " "));) { char *e = strchr(l, '='); if (e) { *e = 0; remap_parse(l, e + 1); } }
    remap_loaded(); remap_keep_menu();
}
static void news(const char *what, const char *lines, int want) {  /* is the page "New default buttons" due? */
    file(lines); printf("%s new buttons, %s: %d\n", remap_news == want ? "PASS" : "FAIL", what, remap_news); if (remap_news != want) bad = 1;
}
#define NEW "west east lb rstick west north lb,rb / C - Q R C V Q,E"
int main(void) {
    remap_set_key_names(kn, kf);
    file(""); is("no file", NEW);
    file("pad_x=west pad_y=north pad_l=lb pad_b=east key_x=C key_y=V key_l=Q"); is("an old file, untouched", NEW);
    file("pad_x=north pad_y=west"); is("X and Y swapped: the map on their X; the battle as they had it", "north east lb rstick west lb,rb north / C - Q R C V Q,E");
    file("key_x=V key_y=C"); is("the keys of X and Y swapped", "west east lb rstick west north lb,rb / - - Q R C Q,E V");
    file("pad_ff=rstick pad_l=rt pad_run=lb key_ff=R"); is("R3, LB and the key R have another job", "west east rt - west north rt,rb / C - Q - C V Q,E");
    remap_defaults(); is("the same player, Reset", NEW);
    file("pad_ff=west pad_x=none"); is("X given to fast-forward: nothing is taken from it", "- east lb rstick north lb,rb - / C - Q R C V Q,E");
    file("pad_map=none pad_auto=lb"); is("a new file: its own lines count", "- east lb rstick lb north rb / C - Q R C V Q,E");
    file("pad_x=north pad_y=west pad_l=lt pad_run=lb pad_r=none"); is("X and Y swapped, L moved, no R: the next hero on their L only", "north east lt rstick west lt north / C - Q R C V Q,E");
    file("pad_next=misc1 pad_all=lb key_all=none"); is("a new file: one / all on one button, no key", "west east lb rstick west misc1 lb / C - Q R C V -");
    remap_defaults(); is("Reset", NEW);
    if (remap_place_of_pad(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, 1, 1) != RM_ALL || remap_place_of_pad(SDL_GAMEPAD_BUTTON_NORTH, 1, 1) != RM_NEXT) { puts("FAIL the on-screen pad's table"); bad = 1; }
    remap_bind_pad(RM_X, 0, SDL_GAMEPAD_BUTTON_NORTH); is("X put on north: all jobs of the two buttons change places", "north east lb rstick north west lb,rb / C - Q R C V Q,E");
    remap_defaults(); remap_bind_pad(RM_FF, 0, SDL_GAMEPAD_BUTTON_RIGHT_STICK); is("fast-forward put on R3", "west east lb rt west north lb,rb / C - Q R C V Q,E");
    remap_defaults(); remap_bind_pad(RM_MAP, 0, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER); is("the map put on LB: only the walking ones move", "lb east west rstick west north lb,rb / C - Q R C V Q,E");
    int r = remap_bind_pad(RM_MAP, 0, SDL_GAMEPAD_BUTTON_SOUTH) == RM_REFUSED && remap_bind_pad(RM_RANDOM, 0, SDL_GAMEPAD_BUTTON_BACK) == RM_REFUSED && remap_bind_pad(RM_AUTO, 0, SDL_GAMEPAD_BUTTON_EAST) == RM_REFUSED;
    is("not on A, the settings button, nor B in a battle", "lb east west rstick west north lb,rb / C - Q R C V Q,E"); if (!r) { puts("FAIL refused"); bad = 1; }
    remap_defaults(); remap_bind_pad(RM_A, 1, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1); remap_bind_pad(RM_MAP, 1, SDL_GAMEPAD_BUTTON_LEFT_PADDLE1); remap_bind_pad(RM_SPRINT, 1, SDL_GAMEPAD_BUTTON_LEFT_PADDLE2);
    is("back buttons as extra ones: nothing else moves", "west,paddle2 east,paddle4 lb rstick west north lb,rb / C - Q R C V Q,E");
    if (remap_action_of_pad(SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1) != RM_A || remap_action_of_pad(SDL_GAMEPAD_BUTTON_SOUTH) != RM_A || remap_place_of_pad(SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, 0, 0) != RM_MAP ||
        remap_place_of_pad(SDL_GAMEPAD_BUTTON_LEFT_PADDLE2, 0, 0) != RM_SPRINT) { puts("FAIL the back buttons"); bad = 1; }
    file("pad_a=south,paddle1 pad_map=west,misc4 pad_auto=west pad_x=west"); if (remap_pad2[RM_A] != SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1 || remap_pad2[RM_MAP] != SDL_GAMEPAD_BUTTON_MISC4 || remap_pad2[RM_AUTO] >= 0) { puts("FAIL read from the file"); bad = 1; }
    is("two buttons in the file", "west,misc4 east lb rstick west north lb,rb / C - Q R C V Q,E");
    remap_bind_pad(RM_A, 1, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1); if (remap_pad2[RM_A] >= 0) { puts("FAIL the same button again takes it away"); bad = 1; }
    news("no file", "", 0); news("a launcher's new file", "settings_version=3 window_mode=windowed", 0); news("a file of 0.9.3.1", "pad_x=west pad_y=north key_x=C", 1);
    news("own buttons in a file of 0.9.3.1", "pad_x=north pad_y=west", 1); news("a file of 0.9.4 on another path", "pad_x=west pad_map=west", 0);
    news("not shown yet", "pad_x=west pad_map=west new_buttons=due", 1); news("shown", "pad_x=west pad_map=west new_buttons=seen", 0); news("shown, an old file", "pad_x=west new_buttons=seen", 0);
    remap_news = 1; remap_defaults(); if (!remap_news) { puts("FAIL Reset takes the page away"); bad = 1; }
    file("key_map=none,Q"); if (!remap_glyph_key(OVG_P_MAP) || strcmp(remap_glyph_key(OVG_P_MAP), "Q")) { puts("FAIL the second key's sign"); bad = 1; }
    remap_defaults();
    if (remap_action_of_pad(SDL_GAMEPAD_BUTTON_WEST) != RM_X || remap_action_of_key(SDL_SCANCODE_C) != RM_X) { puts("FAIL X is X"); bad = 1; }
    puts(bad ? "BAD" : "GOOD");
    return bad;
}
