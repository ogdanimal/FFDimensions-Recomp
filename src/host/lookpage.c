/* See lookpage.h. */
#include "lookpage.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lookpic.h"
#include "menukit.h"

/* page units (1920 x 1080), in menukit.h's window */
enum { TITLE_Y = 251, CARD_X = 142, CARD_Y = 286, CARD_W = 532, CARD_H = 470, CARD_STEP = 552, PIC_IN = 18, PIC_W = CARD_W - 2 * PIC_IN, PIC_H = 280,
       NAME_Y = 363, LINE_Y = 420, LINE_STEP = 32,  /* from the card's top */
       MORE_X = 780, MORE_Y = 772, MORE_W = 360, MORE_H = 54, HINT_Y = 868 };
static const struct { const char *name, *line[2]; } k_card[3] = {
    {"All pixel art", {"Everything in the art", "you added."}},
    {"Pixel heroes, HD world", {"Pixel characters and monsters,", "towns and maps in HD."}},
    {"All HD", {"Your pixel art waits", "until you want it."}},
};
static const char TITLE[] = "How should your game look?", MORE[] = "Customize...", HINT[] = "You can change this any time: Settings, then Pixel Mode.";
void lookpage_draw(void *page) {
    const lookpage_t *g = page;
    bp_text(960, TITLE_Y, TITLE, mk_fit(TITLE, MK_TITLE, 30, MK_WIN_W - 4 * MK_EDGE), MK_WHITE, 1);
    float name = MK_NAME, line = MK_LINE;  /* one size for the three cards */
    for (int i = 0; i < 3; i++) {
        name = mk_fit(k_card[i].name, name, 20, CARD_W - 2 * PIC_IN);
        for (int l = 0; l < 2; l++) line = mk_fit(k_card[i].line[l], line, 16, CARD_W - 2 * PIC_IN);
    }
    for (int i = 0; i < 3; i++) {
        const float x = (float)(CARD_X + i * CARD_STEP), mid = x + CARD_W / 2.f;
        if (i == g->focus) mk_bar(x, CARD_Y, CARD_W, CARD_H);
        mk_picture(x + PIC_IN, CARD_Y + PIC_IN, PIC_W, PIC_H, LP_LOOK_PIXEL + i, 0, g->pack);
        bp_text(mid, CARD_Y + NAME_Y, k_card[i].name, name, MK_WHITE, 1);
        for (int l = 0; l < 2; l++) bp_text(mid, (float)(CARD_Y + LINE_Y + l * LINE_STEP), k_card[i].line[l], line, i == g->focus ? MK_WHITE : mk_soft(), 1);
        if (i == g->focus && !g->touch) mk_hand(mid - bp_text_width(k_card[i].name, name) / 2, CARD_Y + NAME_Y - 12, 0);
    }
    if (g->focus == LOOK_CUSTOM || g->touch) mk_bar(MORE_X, MORE_Y, MORE_W, MORE_H);
    bp_text_box(MORE_X, MORE_Y, MORE_W, MORE_H, MORE, MK_BUTTON, MK_WHITE);
    if (g->focus == LOOK_CUSTOM && !g->touch) mk_hand(960 - bp_text_width(MORE, MK_BUTTON) / 2, MORE_Y + MORE_H / 2.f, 0);
    if (g->hint) bp_text(960, HINT_Y, HINT, mk_fit(HINT, line < MK_HINT ? line : MK_HINT, 16, MK_WIN_W - 4 * MK_EDGE), mk_soft(), 1);
}
int lookpage_at(float x, float y) {
    for (int i = 0; i < 3; i++) if (x >= CARD_X + i * CARD_STEP && x < CARD_X + i * CARD_STEP + CARD_W && y >= CARD_Y && y < CARD_Y + CARD_H) return i;
    return x >= MORE_X && x < MORE_X + MORE_W && y >= MORE_Y && y < MORE_Y + MORE_H ? LOOK_CUSTOM : -1;
}

/* ---- the looks and the settings ---- */
static int hero_kind(int c) { return c == PXC_FIELDCHR || c == PXC_BATTLECHR || c == PXC_PORTRAIT || c == PXC_MON; }  /* "Pixel heroes, HD world": pixel art */
const char *look_pack(const settings_t *s) {
    const char *def = getenv("FFD_SETS_DEFAULT"), *one = NULL;
    if (!def || !*def) def = PXSET_FIRST;
    for (int c = 1; c < PXC_COUNT; c++) {
        if (s->pix_src[c] == PXS_ORIG || !settings_pix_kind(c)) continue;
        const char *id = settings_art_set(s, c);
        if (one && strcmp(one, id)) return def;  /* a mix: a look starts from the usual pack, not from one kind's */
        one = id;
    }
    return one ? one : def;
}
int look_now(const settings_t *s) {
    if (!s->pixel_mode) return LOOK_HD;
    const char *pack = look_pack(s);
    int is[3] = {1, 1, 1};
    for (int c = 1; c < PXC_COUNT; c++) {
        const int hd = s->pix_src[c] == PXS_ORIG;
        if (!settings_pix_kind(c)) continue;  /* (no pictures of it: it has no row and looks the same either way) */
        if (!hd && strcmp(settings_art_set(s, c), pack)) return LOOK_CUSTOM;
        if (hd) is[LOOK_PIXEL] = 0; else is[LOOK_HD] = 0;
        if (hd == hero_kind(c)) is[LOOK_HEROES] = 0;
    }
    return is[LOOK_PIXEL] ? LOOK_PIXEL : is[LOOK_HEROES] ? LOOK_HEROES : is[LOOK_HD] ? LOOK_HD : LOOK_CUSTOM;
}
void look_set(settings_t *s, int look) {
    if (look == LOOK_HD) { s->pixel_mode = 0; return; }
    if (look != LOOK_PIXEL && look != LOOK_HEROES) return;
    char pack[PXSET_ID];
    const char *def = getenv("FFD_SETS_DEFAULT");
    snprintf(pack, sizeof pack, "%s", look_pack(s));
    const int own = strcmp(pack, def && *def ? def : PXSET_FIRST) != 0;
    s->pixel_mode = 1;
    for (int c = 1; c < PXC_COUNT; c++) {
        s->pix_src[c] = look == LOOK_HEROES && !hero_kind(c) ? PXS_ORIG : own ? PXS_SET : PXS_AUTO;
        snprintf(s->pix_set[c], sizeof s->pix_set[c], "%s", s->pix_src[c] == PXS_SET ? pack : "");
    }
    s->pix_preset = settings_pix_preset_of(s);  /* (what the Art row says) */
}
