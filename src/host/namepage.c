/* See namepage.h. Drawn with bluepage.c on a 1920 x 1080 page, in three layers: the page (once), the name (when it changes), the hand (when it moves). */
#include "namepage.h"
#include "bluepage.h"
#include "settings_ui.h"  /* settings_ui_window */
#include "textbox.h"
#include "../gfx/gl1.h"
#include "../runtime/font.h"
#include "../runtime/jobart.h"
#include "../runtime/pixpack.h"
#include "../runtime/runtime.h"
#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RGB(r, g, b) (0xff000000u | (uint32_t)(b) << 16 | (uint32_t)(g) << 8 | (uint32_t)(r))
static const uint32_t WHITE = RGB(255, 255, 255), SOFT = RGB(196, 206, 240), GREY = RGB(112, 122, 176), LINE = RGB(120, 140, 225), GOLD = RGB(255, 222, 140), LIT = RGB(92, 116, 224),
                      BACK = RGB(6, 8, 30), BAR = RGB(10, 14, 24), WORD = RGB(225, 230, 245), CAP = RGB(70, 80, 116);
/* ---- the page: places in page units, y of a text = its baseline */
static const struct { float x, y, w, h; } HERO = {60, 40, 300, 330}, ASK = {380, 40, 700, 100}, NAME = {380, 160, 700, 210}, TELL = {1100, 40, 760, 330}, KEYS = {60, 390, 1800, 610};
enum { TOP = 470, PITCH = 94, ROWS = 6, COLS = 20, PLACES = 6, FOOT = 350, BAR_H = 54 };
static const float PLACE = 84;                          /* from one letter's place of the name to the next */
typedef struct { float x, px, py, z; const char *row[ROWS]; } block_t;
typedef struct { const char *name; block_t b[3]; } page_t;  /* name: what LB RB say when this is the next page */
#define UPPER {170, 90, PITCH, 50, {"ABCDE", "FGHIJ", "KLMNO", "PQRST", "UVWXY", "Z"}}
#define LOWER {640, 90, PITCH, 50, {"abcde", "fghij", "klmno", "pqrst", "uvwxy", "z"}}
#define DIGITS {1110, 90, PITCH, 50, {"12345", "67890", "!?/:\"", "'-.,&"}}
#define ACCENTS {{170, 90, PITCH, 50, {"ÀÁÂÄÃ", "ÇÈÉÊË", "ÌÍÎÏÑ", "ÒÓÔÖÕ", "ÙÚÛÜŸ", "ÆŒ"}}, {640, 90, PITCH, 50, {"àáâäã", "çèéêë", "ìíîïñ", "òóôöõ", "ùúûüÿ", "æœß"}}, \
                 {1110, 90, PITCH, 50, {"#%+*=", "()<>~", "_@;$", "¿¡", "/:\",&"}}}
static const page_t EN[] = {{"ABC", {UPPER, LOWER, DIGITS}}, {"More letters", ACCENTS}},
    FR[] = {{"ABC", {UPPER, LOWER, {1110, 90, PITCH, 50, {"12345", "67890", "'-.!?", "àâçéè", "êëîïô", "ùûüœæ"}}}}, {"Autres lettres", ACCENTS}},
    ES[] = {{"ABC", {UPPER, LOWER, {1110, 90, PITCH, 50, {"12345", "67890", "'-.,&", "!?¡¿", "áéíóú", "ñü"}}}}, {"Más letras", ACCENTS}},
    HANS[] = {{"ABC", {UPPER, LOWER, DIGITS}}, {"更多字符", ACCENTS}}, HANT[] = {{"ABC", {UPPER, LOWER, DIGITS}}, {"更多字元", ACCENTS}}, KO[] = {{"ABC", {UPPER, LOWER, DIGITS}}, {"다른 문자", ACCENTS}},
    JA[] = {{"かな", {{130, 71, 116, 44, {"あかさたなはまやらわ", "いきしちにひみゆりを", "うくすつぬふむよるん", "えけせてねへめーれ゛", "おこそとのほも・ろ小"}},
                      {880, 71, 116, 44, {"アカサタナハマヤラワ", "イキシチニヒミユリヲ", "ウクスツヌフムヨルン", "エケセテネヘメーレ゛", "オコソトノホモ・ロ小"}}}},
            {"英数字", {UPPER, LOWER, DIGITS}}, {"記号", ACCENTS}};
enum { C_SPACE, C_DELETE, C_RESET, C_ACCEPT, C_COUNT };
static const int CMD_ROW[C_COUNT] = {0, 1, 3, 5};
/* our own words; those of the game are taken from it: 211 "Enter a name.", 492 "Reset to default", 112 "Accept" */
typedef struct { int lang; const page_t *page; int np; const char *space, *del, *type, *ask, *reset, *accept; } words_t;
#define PAGES(p) p, (int)(sizeof p / sizeof p[0])
static const words_t WORDS[] = {
    {1, PAGES(EN), "Space", "Delete", "Type", "Enter a name.", "Reset to default", "Accept"},
    {0, PAGES(JA), "スペース", "削除", "入力", "名前を入力してください", "デフォルトに戻す", "決定"},
    {2, PAGES(FR), "Espace", "Effacer", "Saisir", "Saisissez un nom.", "Initialiser", "Confirmer"},
    {6, PAGES(HANS), "空格", "删除", "输入", "请输入名字", "恢复默认", "确定"},
    {7, PAGES(HANT), "空格", "刪除", "輸入", "請輸入名字", "恢復預設", "確定"},
    {8, PAGES(KO), "스페이스", "삭제", "입력", "이름을 입력하십시오.", "기본 설정으로", "결정"}},
    SPANISH = {1, PAGES(ES), "Espacio", "Borrar", "Escribir", "Escribe un nombre.", "Nombre original", "Aceptar"};

static struct {
    const words_t *w;
    padui_name_t i;
    char line[5][200];     /* the description's lines */
    int n;
    uint8_t hero[50 * 50 * 4];
    int has_hero, page, row, col;  /* col COLS = the words on the right, row = which */
    unsigned gen;          /* +1 for every page opened */
    float k, ox, oy;       /* the last picture's */
    float key[2][4];       /* on the key line, for the mouse: "more letters" */
} P;

static const char *word(int id, const char *own) { const char *s = padui_sysmsg(id); return s && *s ? s : own; }
static float cmd_x(void) { return P.w->lang == 0 ? 1650 : 1580; }
/* ---- the letters: a grid of the page's blocks side by side */
static const block_t *key_at(int row, int col, char out[8], float *x, float *y) {  /* NULL = nothing there */
    const page_t *p = &P.w->page[P.page];
    out[0] = 0;
    for (int b = 0; b < 3 && p->b[b].z > 0; b++) {
        const int wide = p->b[b].px < 80 ? 10 : 5;
        if (col >= wide) { col -= wide; continue; }
        const char *s = row < ROWS ? p->b[b].row[row] : NULL;
        for (; s && *s; s += ov_utf8_len((unsigned char)*s)) {
            if (col--) continue;
            const int n = ov_utf8_len((unsigned char)*s);
            memcpy(out, s, (size_t)n); out[n] = 0;
            const char *f = p->b[b].row[row];
            int c = 0;
            for (; f < s; f += ov_utf8_len((unsigned char)*f)) c++;
            *x = p->b[b].x + p->b[b].px * (float)c; *y = TOP + p->b[b].py * (float)row;
            return &p->b[b];
        }
        return NULL;
    }
    return NULL;
}
static int is_key(int row, int col) { char t[8]; float x, y; return row >= 0 && row < ROWS && key_at(row, col, t, &x, &y) != NULL; }
static int greyed(int cmd) { return cmd == C_RESET && !P.i.def[0]; }
static int row_of_y(float y, int col) {  /* the letters' row next to y that has something in this column (col < 0: in any) */
    int best = 0;
    float d = 1e9f;
    for (int r = 0; r < ROWS; r++) for (int c = col < 0 ? 0 : col; c < (col < 0 ? COLS : col + 1); c++) {
        char t[8]; float kx, ky;
        if (key_at(r, c, t, &kx, &ky) && fabsf(ky - y) < d) { d = fabsf(ky - y); best = r; }
    }
    return best;
}
static void move(int dx, int dy) {
    char t[8];
    float x, y;
    if (P.col == COLS) {
        if (dy) { P.row = (P.row + dy + C_COUNT) % C_COUNT; return; }
        P.row = row_of_y((float)(TOP + PITCH * CMD_ROW[P.row]), -1);
        P.col = dx < 0 ? COLS - 1 : 0;
        while (!is_key(P.row, P.col)) P.col += dx < 0 ? -1 : 1;
        return;
    }
    if (dy) { do P.row = (P.row + dy + ROWS) % ROWS; while (!is_key(P.row, P.col)); return; }
    key_at(P.row, P.col, t, &x, &y);
    for (int c = P.col + dx; c >= 0 && c < COLS; c += dx) if (is_key(P.row, c)) { P.col = c; return; }
    P.col = COLS;  /* past either end: the words. The nearest one; halfway between two it is not Reset */
    float d = 1e9f;
    int best = 0;
    for (int i = 0; i < C_COUNT; i++) { const float e = fabsf((float)(TOP + PITCH * CMD_ROW[i]) - y) + (i == C_RESET ? .5f : 0); if (e < d) { d = e; best = i; } }
    P.row = best;
}
static void other_page(int d) {
    P.page = (P.page + d + P.w->np) % P.w->np;
    padui_sound(1);
    if (P.col == COLS || is_key(P.row, P.col)) return;
    while (P.col && !is_key(P.row, P.col)) { P.col--; if (!is_key(P.row, P.col)) for (int r = P.row; r >= 0; r--) if (is_key(r, P.col)) { P.row = r; break; } }
    /* the first column: the new page may have fewer rows there (Japanese: "Z" in the sixth row, five rows of kana). The nearest row that has a key (review 12-24) */
    for (int r = P.row; r >= 0 && !is_key(P.row, P.col); r--) if (is_key(r, P.col)) P.row = r;
}
/* ---- what the keys do */
static void act(void) {
    char t[8];
    float x, y;
    if (P.col < COLS) {
        if (!key_at(P.row, P.col, t, &x, &y)) return;
        if (P.w->lang == 0 && !strcmp(t, "゛")) padui_sound(textbox_modify(0) ? 1 : 3);
        else if (P.w->lang == 0 && !strcmp(t, "小")) padui_sound(textbox_modify(1) ? 1 : 3);
        else textbox_input(t);
        return;
    }
    switch (P.row) {
    case C_SPACE: textbox_input(" "); break;
    case C_DELETE: textbox_key(TEXTBOX_BACKSPACE); break;
    case C_RESET: if (greyed(C_RESET)) { padui_sound(3); break; } padui_sound(1); textbox_set(P.i.def); break;
    default: textbox_key(TEXTBOX_ENTER); break;
    }
}
static void pad(int b) {
    switch (b) {
    case PB_UP: move(0, -1); padui_sound(1); break;
    case PB_DOWN: move(0, 1); padui_sound(1); break;
    case PB_LEFT: move(-1, 0); padui_sound(1); break;
    case PB_RIGHT: move(1, 0); padui_sound(1); break;
    case PB_L: other_page(-1); break;
    case PB_R: other_page(1); break;
    case PB_A: act(); break;
    case PB_B: case PB_X: textbox_key(TEXTBOX_BACKSPACE); break;  /* (there is nothing to go back to) */
    case PB_START: textbox_key(TEXTBOX_ENTER); break;
    default: break;
    }
}
static SDL_Window *g_win;
#ifdef __ANDROID__
static void screen_keyboard(int on) {
    SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, on ? "auto" : "0");
    if (g_win && SDL_TextInputActive(g_win)) SDL_StopTextInput(g_win);
    if (g_win) SDL_StartTextInput(g_win);
}
#endif
static void click(float wx, float wy) {
    if (P.k <= 0) return;
    const float x = (wx - P.ox) / P.k, y = (wy - P.oy) / P.k;
    if (wx >= P.key[0][0] && wx < P.key[0][2] && wy >= P.key[0][1] && wy < P.key[0][3]) { other_page(1); return; }
#ifdef __ANDROID__
    if (x >= NAME.x && x < NAME.x + NAME.w && y >= NAME.y && y < NAME.y + NAME.h) { screen_keyboard(1); return; }
#endif
    for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) {
        char t[8];
        float kx, ky;
        const block_t *b = key_at(r, c, t, &kx, &ky);
        if (b && fabsf(x - kx) <= b->px / 2 && fabsf(y - (ky - b->z * .38f)) <= b->py / 2) { P.row = r; P.col = c; act(); return; }
    }
    if (x >= cmd_x() - 40 && x < KEYS.x + KEYS.w)
        for (int i = 0; i < C_COUNT; i++) if (fabsf(y - (float)(TOP + PITCH * CMD_ROW[i] - 14)) <= PITCH / 2) { P.row = i; P.col = COLS; act(); return; }
}
static int open_page(void) {
    padui_name_t i;
    if (!ctrlui_active() || !padui_name_info(&i)) return 0;
    const unsigned gen = P.gen + 1;
    memset(&P, 0, sizeof P);
    P.i = i; P.gen = gen; P.w = &WORDS[0];
    for (size_t k = 0; k < sizeof WORDS / sizeof WORDS[0]; k++) if (WORDS[k].lang == font_language) P.w = &WORDS[k];
    if (langpack_active()) P.w = &SPANISH;
    for (const char *s = i.text; *s && P.n < 5; ) {  /* (some lines end with a space) */
        size_t n = strcspn(s, "\r\n"), a = 0, e = n;
        while (a < e && s[a] == ' ') a++;
        while (e > a && s[e - 1] == ' ') e--;
        if (e > a) snprintf(P.line[P.n++], sizeof P.line[0], "%.*s", (int)(e - a), s + a);
        s += n + (s[n] != 0);
    }
    int w = 0, h = 0;  /* the field figure without a job; first cell: standing, facing the player */
    uint8_t *hd = jobart_sheet(13 + i.who, 0, &w, &h), *own = hd ? pixpack_sheet(13 + i.who, 0, w, h) : NULL, *px = own ? own : hd;
    P.has_hero = px && w >= 50 && h >= 50;
    if (P.has_hero) for (int y = 0; y < 50; y++) memcpy(P.hero + (size_t)y * 50 * 4, px + (size_t)y * (size_t)w * 4, 50 * 4);
    free(hd); free(own);
    rt_log("name page: member %d, default \"%s\", %d lines, figure %d\n", i.who, i.def, P.n, P.has_hero);
    return 1;
}
/* ---- the picture */
static float fit(const char *s, float z, float least, float wide) { while (z > least && bp_text_width(s, z) > wide) z -= 1; return z; }
static void figure(ov_canvas *c) {
    int a = 50, b = -1, u = -1, zoom = (int)(6.2f * P.k);  /* whole pixels only */
    if (zoom < 1) zoom = 1;
    #define PX(x, y) (P.hero + ((size_t)(y) * 50 + (size_t)(x)) * 4)
    for (int y = 0; y < 50; y++) for (int x = 0; x < 50; x++) if (PX(x, y)[3] > 127) { if (x < a) a = x; if (x > b) b = x; if (y > u) u = y; }
    if (b < 0) return;
    const int left = (int)(P.ox + (HERO.x + HERO.w / 2) * P.k - (float)((b - a + 1) * zoom) / 2 + .5f), top = (int)(P.oy + FOOT * P.k + .5f) - (u + 1) * zoom;
    for (int y = 0; y < (u + 1) * zoom; y++) for (int x = 0; x < (b - a + 1) * zoom; x++) {
        const uint8_t *q = PX(a + x / zoom, y / zoom);
        if (q[3] > 127 && left + x >= 0 && left + x < c->w && top + y >= 0 && top + y < c->h) memcpy(c->px + ((size_t)(top + y) * (size_t)c->w + (size_t)(left + x)) * 4, q, 3);
    }
    #undef PX
}
static void command(int i, uint32_t c) {
    const char *const s = i == C_SPACE ? P.w->space : i == C_DELETE ? P.w->del : i == C_RESET ? word(492, P.w->reset) : word(112, P.w->accept);
    const float x = cmd_x(), y = (float)(TOP + PITCH * CMD_ROW[i]), room = KEYS.x + KEYS.w - 34 - x;
    float z = fit(s, 36, 28, room);
    if (bp_text_width(s, z) <= room) { bp_text(x, y, s, z, c, 0); return; }
    /* two lines: at the last space that fits, else where katakana ends (Japanese), else after the last letter that fits */
    char l[120];
    size_t cut = 0, kana = 0, space = 0;
    snprintf(l, sizeof l, "%s", s);
    for (size_t n = 0; l[n]; ) {
        const size_t e = n + (size_t)ov_utf8_len((unsigned char)l[n]);
        const char was = l[e];
        l[e] = 0;
        const int ok = bp_text_width(l, 34) <= room;
        l[e] = was;
        if (!ok) break;
        cut = e;
        if (was == ' ') space = e;
        if (e >= 3 && (unsigned char)l[e - 3] == 0xE3 && (unsigned char)l[e - 2] >= 0x82 && (unsigned char)was == 0xE3 && (unsigned char)l[e + 1] == 0x81) kana = e;
        n = e;
    }
    cut = space ? space : kana ? kana : cut;
    const char *rest = l + cut + (l[cut] == ' ');
    bp_text(x, y + 44, rest, fit(rest, 34, 16, room), c, 0);
    l[cut] = 0;
    bp_text(x, y, l, 34, c, 0);
}
static void window(ov_canvas *c, float x, float y, float w, float h) { settings_ui_window(c, P.k, P.ox, P.oy, x, y, w, h); }
static void cap(ov_canvas *c, int x, int y, int w, int h, const char *s, float z) {  /* a key of the keyboard */
    ov_fill(c, x, y, w, h, CAP);
    ov_outline(c, x, y, w, h, h / 16 > 1 ? h / 16 : 1, WORD);
    ov_text(c, x + (w - ov_text_width(z, s)) / 2, y + (h - ov_font_height(z)) / 2, z, s, WORD);
}
static void key_line(ov_canvas *c, int style) {
    const char *const more = P.w->page[(P.page + 1) % P.w->np].name, *const ok = word(112, P.w->accept);
    int from = c->w;
    const int y0 = c->h - (int)(BAR_H * P.k + .5f);
    if (style == CTRLUI_KEYBOARD) {  /* the letters are typed: only the keys that do more, whatever the player bound */
        static const char *const key[3] = {"Tab", "Backspace", "Enter"};
        const char *const say[3] = {more, P.w->del, ok};
        const float z = 24 * P.k;
        const int h = (int)(36 * P.k), y = y0 + (c->h - y0 - h) / 2;
        int x = c->w - (int)(36 * P.k);
        ov_fill(c, 0, y0, c->w, c->h - y0, BAR);
        for (int i = 2; i >= 0; i--) {
            x -= ov_text_width(z, say[i]);
            ov_text(c, x, y0 + (int)((BAR_H * P.k - 1.17f * z) / 2), z, say[i], WORD);
            const int w = ov_text_width(z, key[i]) + (int)(20 * P.k);
            x -= (int)(14 * P.k) + w;
            cap(c, x, y, w, h, key[i], z);
            if (!i) from = x;
            else x -= (int)(34 * P.k);
        }
        P.key[0][2] = (float)from + (float)ov_text_width(z, key[0]) + 34 * P.k + (float)ov_text_width(z, more);
    } else {
        const int b[5] = {OVG_L, OVG_R, OVG_A, OVG_X, OVG_START};
        const char *const l[5] = {"", more, P.w->type, P.w->del, ok};
        const float z = 24 * P.k;
        bp_keys_mapped = 1;
        bp_keys(c, P.k, style, b, l, 5);
        bp_keys_mapped = 0;
        int x = c->w - (int)(36 * P.k);  /* where bp_keys put the first two */
        for (int i = 4; i >= 0; i--) {
            if (l[i][0]) { x -= ov_text_width(z, l[i]); if (i == 1) P.key[0][2] = (float)(x + ov_text_width(z, l[i])); x -= (int)(14 * P.k); }
            x -= ov_glyph_width((int)(34 * P.k), style, b[i]);
            from = x;
            x -= (int)((i > 0 && !l[i - 1][0] ? 8 : 34) * P.k);
        }
    }
    P.key[0][0] = (float)from; P.key[0][1] = (float)y0; P.key[0][3] = (float)c->h;
}
static void draw_page(ov_canvas *c, int w, int h, int style) {
    ov_begin(c, w, h, BACK);
    window(c, HERO.x, HERO.y, HERO.w, HERO.h);
    window(c, ASK.x, ASK.y, ASK.w, ASK.h);
    window(c, NAME.x, NAME.y, NAME.w, NAME.h);
    window(c, TELL.x, TELL.y, TELL.w, TELL.h);
    window(c, KEYS.x, KEYS.y, KEYS.w, KEYS.h);
    bp_view(c, P.k, P.ox, P.oy);
    if (P.has_hero) figure(c);
    const char *const ask = word(211, P.w->ask);
    bp_text_vc(ASK.x + 40, ASK.y, ASK.h, ask, fit(ask, 38, 16, ASK.w - 80), WHITE, 0);
    float z = 38;  /* the description: each line in the middle, all of them in the middle of the window, in the size the longest needs */
    for (int i = 0; i < P.n; i++) z = fit(P.line[i], z, 12, TELL.w - 90);
    while (z > 12 && z * 1.55f * (float)P.n > TELL.h - 40) z -= 1;
    int x0, x1, t, u, t1, u1;
    if (P.n && ov_text_ink(z * P.k, P.line[0], &x0, &t, &x1, &u) && ov_text_ink(z * P.k, P.line[P.n - 1], &x0, &t1, &x1, &u1)) {
        const float step = z * 1.55f, ink0 = (float)t / P.k, base = .927734f * z;               /* the ink from the first line's top to the last line's foot */
        const float all = step * (float)(P.n - 1) + base - ink0, y = TELL.y + (TELL.h - all) / 2 + base - ink0;
        for (int i = 0; i < P.n; i++) bp_text(TELL.x + TELL.w / 2, y + step * (float)i, P.line[i], z, WHITE, 1);
    }
    for (int r = 0; r < ROWS; r++) for (int k = 0; k < COLS; k++) {
        char s[8];
        float x, y;
        const block_t *b = key_at(r, k, s, &x, &y);
        if (b) bp_text(x, y, s, b->z, WHITE, 1);
    }
    bp_rect(cmd_x() - 50, 430, 2, 530, 0, LINE, LINE, .7f);
    for (int i = 0; i < C_COUNT; i++) command(i, greyed(i) ? GREY : i == C_ACCEPT ? WHITE : SOFT);
    key_line(c, style);
}
static void crop(ov_canvas *o, const ov_canvas *c, const int r[4]) {
    ov_begin(o, r[2], r[3], BACK);
    for (int y = 0; y < r[3]; y++) memcpy(o->px + (size_t)y * (size_t)o->w * 4, c->px + ((size_t)(r[1] + y) * (size_t)c->w + (size_t)r[0]) * 4, (size_t)o->w * 4);
    bp_view(o, P.k, P.ox - (float)r[0], P.oy - (float)r[1]);
}
static void box(int r[4], const ov_canvas *c, float x0, float y0, float x1, float y1) {  /* page units -> whole pixels on the picture */
    int a = (int)(P.ox + x0 * P.k), b = (int)(P.oy + y0 * P.k), e = (int)(P.ox + x1 * P.k) + 1, f = (int)(P.oy + y1 * P.k) + 1;
    a = a < 0 ? 0 : a; b = b < 0 ? 0 : b; e = e > c->w ? c->w : e; f = f > c->h ? c->h : f;
    r[0] = a; r[1] = b; r[2] = e > a ? e - a : 1; r[3] = f > b ? f - b : 1;
}
static void draw_name(const char *s) {  /* six places, the arrow under the next one */
    const float x0 = NAME.x + NAME.w / 2 - PLACE * 2.5f, y = NAME.y + NAME.h * .5f + 20;
    int n = 0;
    for (; *s && n < PLACES; n++) {
        char t[8];
        const int l = ov_utf8_len((unsigned char)*s);
        snprintf(t, sizeof t, "%.*s", l, s);
        s += l;
        bp_text(x0 + PLACE * (float)n, y, t, fit(t, 62, 20, PLACE - 6), WHITE, 1);
    }
    for (int i = 0; i < PLACES; i++) bp_rect(x0 + PLACE * (float)i - 33, y + 16, 66, 4, 0, i < n ? WHITE : LINE, i < n ? WHITE : LINE, 1);
    if (n < PLACES) for (int k = 0; k < 11; k++) bp_rect(x0 + PLACE * (float)n - 1 - (float)k * 1.2f, y + 30 + (float)k * 1.6f, 2 + (float)k * 2.4f, 2.2f, 0, GOLD, GOLD, 1);
}
static void draw(int w, int h) {
    if (!textbox_paged()) { gl1_overlay_fill(0, 0, w, h, 6 / 255.f, 8 / 255.f, 30 / 255.f, 1); return; }  /* the page opens with the game's next tick */
    static ov_canvas page, name, hand;
    static int rn[4], rh[4];
    static char shown[64];
    typedef struct { int w, h, page, style, font, own, colour; unsigned gen; } key_t_;
    static key_t_ was;
    static int row = -1, col;
    key_t_ now;
    memset(&now, 0, sizeof now);
    now.w = w; now.h = h; now.page = P.page; now.style = ctrlui_glyph_style(); now.font = font_gen; now.own = font_custom_on; now.colour = settings_ui_window_key(); now.gen = P.gen;
    P.k = (float)w / 1920 < (float)h / 1080 ? (float)w / 1920 : (float)h / 1080;
    P.ox = ((float)w - 1920 * P.k) / 2; P.oy = ((float)h - 1080 * P.k) / 2;
    font_menu = font_custom_on;  /* the player's own font, as in the settings */
    const int anew = memcmp(&now, &was, sizeof now) != 0 || !page.px, other = anew || strcmp(shown, textbox_text()) != 0, moved = anew || row != P.row || col != P.col;
    if (anew) { draw_page(&page, w, h, now.style); was = now; }
    if (other) {
        snprintf(shown, sizeof shown, "%s", textbox_text());
        box(rn, &page, NAME.x + 12, NAME.y + 12, NAME.x + NAME.w - 12, NAME.y + NAME.h - 12);
        crop(&name, &page, rn);
        draw_name(shown);
    }
    if (moved) {
        char s[8];
        float x = cmd_x(), y = (float)(TOP + PITCH * CMD_ROW[P.col == COLS ? P.row : 0]);
        const block_t *b = P.col == COLS ? NULL : key_at(P.row, P.col, s, &x, &y);
        const int ja = b && b->px < 80;  /* the kana stand close: the hand below them */
        if (b) box(rh, &page, x - 110, y - b->z * .38f - 50, x + 50, y + 70); else box(rh, &page, x - 90, y - 60, KEYS.x + KEYS.w - 14, y + 64);
        crop(&hand, &page, rh);
        if (b) {
            const float mid = y - b->z * .38f, half = ja ? 32 : 34;
            bp_rect(x - half, mid - half, 2 * half, 2 * half, 12, LIT, LIT, .75f);
            bp_text(x, y, s, b->z, WHITE, 1);
            const float left = x - bp_text_width(s, b->z) / 2 - 4;
            bp_hand(left + (ja ? 10 : 0), mid + (ja ? 36 : 0), ja ? .36f : .44f);
        } else {
            if (!greyed(P.row)) command(P.row, WHITE);
            bp_hand(x - 8, y - 13, .44f);
        }
        row = P.row; col = P.col;
    }
    font_menu = 0;
    /* (slots 1 to 5: the settings menu, its pages and the run's code) */
    gl1_overlay_rgba_keep(page.px, page.w, page.h, 0, 0, 6, anew);
    gl1_overlay_rgba_keep(name.px, name.w, name.h, rn[0], rn[1], 7, other);
    gl1_overlay_rgba_keep(hand.px, hand.w, hand.h, rh[0], rh[1], 8, moved);
}
static void close_page(void) {
#ifdef __ANDROID__
    SDL_ResetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD);  /* the box for a run code needs the keyboard on the screen again */
#endif
}
void namepage_init(void) {
    static const textbox_page_t t = {open_page, pad, click, draw, close_page};
    textbox_page = &t;
}
void namepage_text_input(SDL_Window *win) {
    g_win = win;
#ifdef __ANDROID__
    /* the keyboard on the screen would cover the letters: only for names our letters cannot write (Chinese, Korean: as before), else after a tap on the name */
    screen_keyboard(!textbox_paged() || font_language >= 6);
#else
    SDL_StartTextInput(win);
#endif
}
void namepage_typed(void) {
#ifndef __ANDROID__  /* (there it is mostly the keyboard on the screen) */
    if (textbox_paged()) ctrlui_input(KEYS_KEYBOARD);
#endif
}
void namepage_test_type(const char *hex) {
    static char typed[16];
    unsigned b;
    size_t n = 0;
    for (; n + 1 < sizeof typed && sscanf(hex, "%2x", &b) == 1; hex += 2) typed[n++] = (char)b;
    typed[n] = 0;
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_TEXT_INPUT;
    e.text.text = typed;
    SDL_PushEvent(&e);
}
