/* Unit test of src/host/remap.c: the settings can always be opened, by the keyboard and by the gamepad (0.9.3.1). SDL's headers only, no library:
 * cc -O1 -Wall -Werror -Wno-enum-compare -Ibuild/deps/sdl-src/include -Ibuild/gen -Isrc/runtime -o build/ut/remap tools/win/remap-test.c && build/ut/remap */
#include "../../src/host/remap.c"

static const struct { int sc; const char *n; } k_names[] = {{SDL_SCANCODE_F1, "F1"}, {SDL_SCANCODE_F11, "F11"}, {SDL_SCANCODE_F12, "F12"}, {SDL_SCANCODE_TAB, "Tab"},
    {SDL_SCANCODE_M, "M"}, {SDL_SCANCODE_RETURN, "Return"}, {SDL_SCANCODE_Z, "Z"}, {SDL_SCANCODE_V, "V"}, {SDL_SCANCODE_AC_BACK, "AC Back"}};
static const char *name_of(int sc) { for (size_t i = 0; i < sizeof k_names / sizeof k_names[0]; i++) if (k_names[i].sc == sc) return k_names[i].n; return ""; }
static int sc_of(const char *n) { for (size_t i = 0; i < sizeof k_names / sizeof k_names[0]; i++) if (!strcmp(k_names[i].n, n)) return k_names[i].sc; return 0; }

static int bad;
/* what a press does: the keys that open the settings (without F11, F12: the program's own; and Android's Back) and the gamepad's buttons */
static void want(const char *what, int kept, int kept_w, const char *keys_w, const char *pads_w) {
    char keys[128] = "", pads[128] = "";
    for (int s = 1; s < SDL_SCANCODE_COUNT; s++)
        if (s != SDL_SCANCODE_F11 && s != SDL_SCANCODE_F12 && s != SDL_SCANCODE_AC_BACK && remap_action_of_key(s) == RM_MENU)
            snprintf(keys + strlen(keys), sizeof keys - strlen(keys), "%s%s", *keys ? " " : "", *name_of(s) ? name_of(s) : "?");
    for (int b = 0; b <= RM_PAD_RT; b++)
        if (remap_action_of_pad(b) == RM_MENU) snprintf(pads + strlen(pads), sizeof pads - strlen(pads), "%s%s", *pads ? " " : "", remap_pad_name(b));
    int ok = kept == kept_w && !strcmp(keys, keys_w) && !strcmp(pads, pads_w);
    printf("%s %s: keys %s, buttons %s, put back %d", ok ? "PASS" : "FAIL", what, keys, pads, kept);
    if (!ok) printf("; wanted %s, %s, %d", keys_w, pads_w, kept_w);
    printf("\n");
    bad |= !ok;
}
static void same(const char *what, int is, int w) { printf("%s %s: %d%s\n", is == w ? "PASS" : "FAIL", what, is, is == w ? "" : " (not as wanted)"); bad |= is != w; }
static int file(const char *lines) {  /* settings.ini's lines, "k=v;k=v" */
    char b[256], *save = NULL;
    remap_defaults();
    snprintf(b, sizeof b, "%s", lines);
    for (char *l = strtok_r(b, ";", &save); l; l = strtok_r(NULL, ";", &save)) { char *e = strchr(l, '='); *e = 0; remap_parse(l, e + 1); }
    return remap_keep_menu();
}

int main(void) {
    remap_set_key_names(name_of, sc_of);
    /* the Remap page */
    remap_defaults();
    want("as delivered", remap_keep_menu(), 0, "F1", "back");
    want("Menu put on the gamepad's Y", remap_bind_pad(RM_MENU, 0, SDL_GAMEPAD_BUTTON_NORTH), 0, "F1", "north");
    same("  Y's job is on Back", remap_pad[RM_Y], SDL_GAMEPAD_BUTTON_BACK);
    remap_defaults();
    want("Menu put on the gamepad's A", remap_bind_pad(RM_MENU, 0, SDL_GAMEPAD_BUTTON_SOUTH), 0, "F1", "south");
    same("  A's job is on Back", remap_pad[RM_A], SDL_GAMEPAD_BUTTON_BACK);
    remap_defaults();
    want("Menu put on M, a free key", remap_bind_key(RM_MENU, 0, SDL_SCANCODE_M), 0, "M F1", "back");
    remap_defaults();
    want("Menu put on Tab", remap_bind_key(RM_MENU, 0, SDL_SCANCODE_TAB), 0, "Tab", "back");
    same("  fast-forward is on F1", remap_key[RM_FF][0], SDL_SCANCODE_F1);
    want("then Tab as Y's second key", remap_bind_key(RM_Y, 1, SDL_SCANCODE_TAB), RM_KEPT_KEY, "F1", "back");
    same("  Y has Tab", remap_action_of_key(SDL_SCANCODE_TAB), RM_Y);
    same("  F1 is gone from fast-forward", remap_key[RM_FF][0], 0);
    remap_defaults();
    remap_bind_pad(RM_A, 1, SDL_GAMEPAD_BUTTON_BACK);
    want("Menu's button as A's second one", remap_keep_menu(), 0, "F1", "back");
    remap_defaults();
    remap_bind_pad(RM_MENU, 1, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1);
    want("Menu on a back button too", remap_keep_menu(), 0, "F1", "back paddle1");
    /* settings.ini, older or edited by hand */
    want("file: no Menu key at all", file("key_menu=none;key_ff=F1"), RM_KEPT_KEY, "F1", "back");
    want("file: no Menu key, F1 free", file("key_menu=none"), 0, "F1", "back");
    want("file: no Menu button, Back is A", file("pad_menu=none;pad_a=back"), RM_KEPT_PAD, "F1", "back");
    want("file: Tab at Menu and at A, F1 is fast-forward", file("key_menu=Tab;key_a=Tab;key_ff=F1"), RM_KEPT_KEY, "F1", "back");
    same("  Tab stays A's", remap_action_of_key(SDL_SCANCODE_TAB), RM_A);
    want("file: Menu on F11, F1 is fast-forward", file("key_menu=F11;key_ff=F1"), RM_KEPT_KEY, "F1", "back");
    want("file: Menu on F12 and M, F1 is fast-forward", file("key_menu=F12,M;key_ff=F1"), 0, "M", "back");
    want("file: Menu on Android's Back, F1 is fast-forward", file("key_menu=AC Back;key_ff=F1"), RM_KEPT_KEY, "F1", "back");
    want("file: north at Menu and at A, Back is Y", file("pad_menu=north;pad_a=north;pad_y=back"), RM_KEPT_PAD, "F1", "back");
    want("file: a choice that works stays (0.9.3's swap)", file("pad_menu=north;pad_y=back;key_menu=Tab;key_ff=F1"), 0, "Tab", "north");
    /* touch sensors that SDL gives as buttons (0.9.7.1): they lock no page and are no answer on the Remap page */
    remap_defaults();
    { static const struct { const char *n; int v, p, first, last; } pads[] = {{"Steam Controller 2025, its puck", 0x28de, 0x1304, 22, 25}, {"Steam Controller 2025, cable", 0x28de, 0x1302, 22, 25}, {"Steam Deck", 0x28de, 0x1205, 22, 25},
          {"HORI for Steam", 0x0f0d, 0x01ab, 22, 23}, {"HORI for Steam, Bluetooth", 0x0f0d, 0x0196, 22, 23}, {"another HORI", 0x0f0d, 0x0001, 0, -1}, {"GameCube", 0x057e, 0x0337, 0, -1}, {"Flydigi", 0x04b4, 0x2412, 0, -1}, {"none known", 0, 0, 0, -1}};
      for (size_t i = 0; i < sizeof pads / sizeof pads[0]; i++) {
          int wrong = 0, page = 0;
          remap_pad_used(pads[i].v, pads[i].p);
          for (int b = -1; b <= RM_PAD_RT; b++) { const int w = b >= pads[i].first && b <= pads[i].last; wrong += remap_pad_touch(pads[i].v, pads[i].p, b) != w || remap_pad_touch_used(b) != w; page += remap_pad_page(pads[i].v, pads[i].p, b) != (remap_action_of_pad(b) >= 0); }
          char t[96]; snprintf(t, sizeof t, "%s: its touch sensors and nothing else", pads[i].n); same(t, wrong, 0); same("  every button with a job counts on a page", page, 0);
      } }
    same("a button without a job doesn't count", remap_pad_page(0x045e, 0x0b12, SDL_GAMEPAD_BUTTON_MISC1), 0);
    remap_bind_pad(RM_A, 1, SDL_GAMEPAD_BUTTON_MISC3);
    same("misc3 given to A by the player: it counts", remap_pad_page(0x057e, 0x0337, SDL_GAMEPAD_BUTTON_MISC3), 1);
    same("  not where it is a sensor", remap_pad_page(0x28de, 0x1304, SDL_GAMEPAD_BUTTON_MISC3), 0);
    remap_defaults();
    return bad;
}
