/* See namepage.h. Drawn with bluepage.c on a 1920 x 1080 page, in three layers: the page (once), the name (when it changes), the hand (when it moves). */
#include "namepage.h"
#include "bluepage.h"
#include "settings_ui.h"  /* settings_ui_window */
#include "textbox.h"
#include "../gfx/gl1.h"
#include "../runtime/font.h"
#include "../runtime/jobart.h"
#include "../runtime/pixpack.h"
#include "../runtime/portraits.h"  /* portraits_member_px */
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
enum { TOP = 470, ROWS = 6, COLS = 20, PLACES = 6, FOOT = 350, BAR_H = 54 };
static const float PLACE = 84;                          /* from one letter's place of the name to the next */
#define FACE 160                                        /* the portrait: its own size */
#define EDGE 8                                          /* .. the window's frame, */
#define SMALL_U 240                                     /* .. the small pixel one: room for so much (portraits_small_size) */
#define FACE_U (HERO.w - 2 * EDGE)                      /* .. and as wide as it is inside (189 px at 1280 x 720): the widest heroes, cut off at both sides, end at the frame */
#define ROUND 10.0f                                     /* .. with its corners */
#define ROWP 117.5f                                     /* from one row to the next (five rows in the window) */
/* a block of keys: x of its first column, the columns' and rows' pitch, the letters' size, its rows (a space = an empty place), its columns,
 * the y of its first row (0 = TOP) */
typedef struct { float x, px, py, z; const char *row[ROWS]; int n; float y0; } block_t;
typedef struct { const char *name; block_t b[3]; } page_t;  /* name: what LB RB say when this is the next page */
/* Owner 12-25 (0.9.2): three pages by LB / RB. Letters: A to Z and a to z, six a row. Numbers: the 26 symbols left, the digits right as a dial pad, half a
 * row lower (0 under the 8). More letters: the accents, one vowel a row. Japanese: the kana first, then these three. Everything the pages of v0.9.1 could
 * type is still here (French and Spanish had their accents beside the digits: now on "More letters", their second page) */
#define UPPER {205, 100, ROWP, 50, {"ABCDEF", "GHIJKL", "MNOPQR", "STUVWX", "YZ"}, 6, 0}
#define LOWER {885, 100, ROWP, 50, {"abcdef", "ghijkl", "mnopqr", "stuvwx", "yz"}, 6, 0}
#define SYMBOLS {205, 100, ROWP, 50, {"!?¡¿.,", ":;'\"-_", "()<>/&", "+*=%#~", "@$"}, 6, 0}
#define DIALPAD {1035, 100, ROWP, 50, {"123", "456", "789", " 0"}, 3, TOP + ROWP / 2}
#define ACC_UP {205, 100, ROWP, 50, {"ÀÁÂÄÃÆ", "ÈÉÊËÇ", "ÌÍÎÏÑ", "ÒÓÔÖÕŒ", "ÙÚÛÜŸ"}, 6, 0}
#define ACC_LO {885, 100, ROWP, 50, {"àáâäãæ", "èéêëç", "ìíîïñ", "òóôöõœ", "ùúûüÿß"}, 6, 0}
#define LATIN(abc, num, more) {abc, {UPPER, LOWER}}, {num, {SYMBOLS, DIALPAD}}, {more, {ACC_UP, ACC_LO}}
/* French and Spanish (ORCH 12-25): the accents second, so the key line under the letters names them: names need é and ñ far more often than 7 */
#define LATIN_ACCENTS(abc, num, more) {abc, {UPPER, LOWER}}, {more, {ACC_UP, ACC_LO}}, {num, {SYMBOLS, DIALPAD}}
static const page_t EN[] = {LATIN("ABC", "Numbers", "More letters")}, FR[] = {LATIN_ACCENTS("ABC", "Chiffres", "Autres lettres")}, ES[] = {LATIN_ACCENTS("ABC", "Números", "Más letras")},
    HANS[] = {LATIN("ABC", "数字", "更多字符")}, HANT[] = {LATIN("ABC", "數字", "更多字元")}, KO[] = {LATIN("ABC", "숫자", "다른 문자")},
    JA[] = {{"かな", {{130, 71, 116, 44, {"あかさたなはまやらわ", "いきしちにひみゆりを", "うくすつぬふむよるん", "えけせてねへめーれ゛", "おこそとのほも・ろ小"}, 10, 0},
                      {880, 71, 116, 44, {"アカサタナハマヤラワ", "イキシチニヒミユリヲ", "ウクスツヌフムヨルン", "エケセテネヘメーレ゛", "オコソトノホモ・ロ小"}, 10, 0}}},
            LATIN("英字", "数字", "その他の文字")};
enum { C_SPACE, C_DELETE, C_RESET, C_ACCEPT, C_COUNT };
static const int CMD_ROW[C_COUNT] = {0, 1, 3, 4};  /* the words stand beside these rows of the letters */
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
    uint8_t *face;         /* the hero's portrait (FACE x FACE, RGBA): it stands in the figure's place */
    int small;             /* .. or this member's small pixel one (portraits.h; -1: none), and .. */
    uint8_t *cut;          /* .. as large as it is drawn, cut_n x cut_n */
    int cut_n;
    int has_hero, page, row, col;  /* col COLS = the words on the right, row = which */
    struct { int ok, row, col, at_row, at_col, dx, dy; } back;  /* the hand left its row or column to reach a key: the opposite press from there goes back */
    unsigned gen;          /* +1 for every page opened */
    float k, ox, oy;       /* the last picture's */
    float key[2][4];       /* on the key line, for the mouse: "more letters" */
} P;

static const char *word(int id, const char *own) { const char *s = padui_sysmsg(id); return s && *s ? s : own; }
static float cmd_x(void) { return P.w->lang == 0 ? 1650 : 1580; }
static float cmd_y(int i) { return TOP + ROWP * (float)CMD_ROW[i]; }
/* ---- the letters: a grid of the page's blocks side by side; col counts through the blocks */
static const block_t *key_at(int row, int col, char out[8], float *x, float *y) {  /* NULL = nothing there */
    const page_t *p = &P.w->page[P.page];
    out[0] = 0;
    for (int b = 0; b < 3 && p->b[b].z > 0; b++) {
        if (col >= p->b[b].n) { col -= p->b[b].n; continue; }
        const char *s = row >= 0 && row < ROWS ? p->b[b].row[row] : NULL;
        int c = 0;
        for (; s && *s; s += ov_utf8_len((unsigned char)*s), c++) {
            if (c < col) continue;
            if (*s == ' ') return NULL;
            const int n = ov_utf8_len((unsigned char)*s);
            memcpy(out, s, (size_t)n); out[n] = 0;
            *x = p->b[b].x + p->b[b].px * (float)c; *y = (p->b[b].y0 > 0 ? p->b[b].y0 : TOP) + p->b[b].py * (float)row;
            return &p->b[b];
        }
        return NULL;
    }
    return NULL;
}
static int key_xy(int row, int col, float *x, float *y) { char t[8]; return key_at(row, col, t, x, y) != NULL; }
static int is_key(int row, int col) { float x, y; return key_xy(row, col, &x, &y); }
static int greyed(int cmd) { return cmd == C_RESET && !P.i.def[0]; }
static int block_of(int col, int *c0, int *c1) {  /* the block that holds this column and its columns c0 .. c1 - 1; -1 = none */
    const page_t *p = &P.w->page[P.page];
    for (int b = 0, at = 0; b < 3 && p->b[b].z > 0; at += p->b[b].n, b++) if (col < at + p->b[b].n) { *c0 = at; *c1 = at + p->b[b].n; return b; }
    return -1;
}
static int blocks(void) { const page_t *p = &P.w->page[P.page]; int n = 0; while (n < 3 && p->b[n].z > 0) n++; return n; }
static int block_rows(int c0, int c1) { int n = 0; for (int r = 0; r < ROWS; r++) for (int c = c0; c < c1; c++) if (is_key(r, c)) { n = r + 1; break; } return n; }  /* (rows are filled from the top) */
static void go(int row, int col, int dx, int dy) {  /* to a key that is not the plain next one: the way back is kept */
    P.back.ok = 1; P.back.row = P.row; P.back.col = P.col; P.back.at_row = row; P.back.at_col = col; P.back.dx = -dx; P.back.dy = -dy;
    P.row = row; P.col = col;
}
/* into block b from the side (dx > 0: its first key of the row, else its last): the row nearest y; halfway between two rows the one numbered `same` */
static int enter_block(int b, float y, int same, int dx) {
    const page_t *p = &P.w->page[P.page];
    int c0 = 0, best = -1, bc = 0;
    float d = 1e9f;
    for (int i = 0; i < b; i++) c0 += p->b[i].n;
    for (int r = 0; r < ROWS; r++) {
        int c = -1;
        float kx, ky = 0;
        for (int k = 0; k < p->b[b].n; k++) { const int q = dx > 0 ? c0 + k : c0 + p->b[b].n - 1 - k; if (key_xy(r, q, &kx, &ky)) { c = q; break; } }
        if (c < 0) continue;
        const float e = fabsf(ky - y) + (r == same ? 0 : .5f);
        if (e < d) { d = e; best = r; bc = c; }
    }
    if (best < 0) return 0;
    go(best, bc, dx, 0);
    return 1;
}
static void move(int dx, int dy) {
    float x = 0, y = 0;
    if (P.back.ok && P.back.at_row == P.row && P.back.at_col == P.col && P.back.dx == dx && P.back.dy == dy) { P.row = P.back.row; P.col = P.back.col; P.back.ok = 0; return; }
    P.back.ok = 0;
    if (P.col == COLS) {  /* the words */
        if (dy) { P.row = (P.row + dy + C_COUNT) % C_COUNT; return; }
        const int cmd = P.row, nb = blocks();
        P.col = COLS;
        for (int i = 0; i < nb; i++) if (enter_block(dx < 0 ? nb - 1 - i : i, cmd_y(cmd), CMD_ROW[cmd], dx)) { P.back.row = cmd; P.back.col = COLS; return; }
        return;
    }
    int c0, c1;
    const int b = block_of(P.col, &c0, &c1);
    if (b < 0 || !key_xy(P.row, P.col, &x, &y)) return;
    if (dy) {  /* the next row of this block, round and round; where it has no key in this column (0 under the 8, Y Z under S T), its nearest key */
        const int nr = block_rows(c0, c1), r = (P.row + dy + nr) % nr;
        if (is_key(r, P.col)) { P.row = r; return; }
        int best = -1;
        float d = 1e9f, kx, ky;
        for (int c = c0; c < c1; c++) if (key_xy(r, c, &kx, &ky) && fabsf(kx - x) < d) { d = fabsf(kx - x); best = c; }
        if (best >= 0) go(r, best, 0, dy);
        return;
    }
    for (int c = P.col + dx; c >= c0 && c < c1; c += dx) if (is_key(P.row, c)) { P.col = c; return; }
    for (int n = b + dx; n >= 0 && n < blocks(); n += dx) if (enter_block(n, y, P.row, dx)) return;
    /* past either end: the words. The nearest one; halfway between two it is not Reset */
    float d = 1e9f;
    int best = 0;
    for (int i = 0; i < C_COUNT; i++) { const float e = fabsf(cmd_y(i) - y) + (i == C_RESET ? .5f : 0); if (e < d) { d = e; best = i; } }
    go(best, COLS, dx, 0);
}
static void other_page(int d) {  /* the hand keeps the nearest place */
    float x = 0, y = 0, kx, ky, best = 1e18f;
    const int on_key = P.col < COLS && key_xy(P.row, P.col, &x, &y);
    P.page = (P.page + d + P.w->np) % P.w->np;
    P.back.ok = 0;
    padui_sound(1);
    if (!on_key) { if (P.col < COLS) { P.row = 0; P.col = 0; } return; }
    for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++)
        if (key_xy(r, c, &kx, &ky) && (kx - x) * (kx - x) + (ky - y) * (ky - y) < best) { best = (kx - x) * (kx - x) + (ky - y) * (ky - y); P.row = r; P.col = c; }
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
        if (b && fabsf(x - kx) <= b->px / 2 && fabsf(y - (ky - b->z * .38f)) <= b->py / 2) { P.row = r; P.col = c; P.back.ok = 0; act(); return; }
    }
    if (x >= cmd_x() - 40 && x < KEYS.x + KEYS.w)
        for (int i = 0; i < C_COUNT; i++) if (fabsf(y - (cmd_y(i) - 14)) <= ROWP / 2) { P.row = i; P.col = COLS; P.back.ok = 0; act(); return; }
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
    free(P.face);
    free(P.cut); P.cut = NULL; P.cut_n = 0;
    P.small = portraits_pixel_on() && portraits_small_px(i.who) ? i.who : -1;
    P.face = P.small >= 0 ? NULL : portraits_member_px(i.who);
    rt_log("name page: member %d, default \"%s\", %d lines, figure %d, portrait %d\n", i.who, i.def, P.n, P.has_hero, P.small >= 0 ? 2 : P.face != NULL);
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
/* owner 12-31: the small pixel portrait, sideways in the middle of the box, its last row on the box's lower inside edge: hard edges, on whole pixels */
static void small_portrait(ov_canvas *c) {
    const int n = portraits_small_size(SMALL_U * P.k), x0 = (int)(P.ox + (HERO.x + HERO.w / 2) * P.k - (float)n / 2 + .5f), y0 = (int)(P.oy + (HERO.y + HERO.h - EDGE) * P.k + .5f) - n;
    const uint8_t *px = portraits_small_px(P.small);
    if (n < 1 || !px) return;
    if (P.cut_n != n) {
        free(P.cut);
        P.cut = malloc((size_t)n * (size_t)n * 4);
        P.cut_n = P.cut ? n : 0;
        if (!P.cut) return;
        portraits_small_cut(px, n, 0, P.cut);
    }
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
        const uint8_t *q = P.cut + ((size_t)y * (size_t)n + (size_t)x) * 4;
        if (!q[3] || x0 + x < 0 || y0 + y < 0 || x0 + x >= c->w || y0 + y >= c->h) continue;
        uint8_t *o = c->px + ((size_t)(y0 + y) * (size_t)c->w + (size_t)(x0 + x)) * 4;
        for (int k = 0; k < 3; k++) o[k] = (uint8_t)((o[k] * (255 - q[3]) + q[k] * q[3] + 127) / 255);
    }
}
/* owner 12-27: the portrait, when there is one: what is drawn of it in the middle, the bust on the window's lower inside edge; one size for every
 * hero, the widest (drawn from edge to edge) from frame to frame, never over it. Each pixel: the part of the picture below it, averaged */
static void portrait(ov_canvas *c) {
    int a = FACE, b = -1;
    for (int y = 0; y < FACE; y++) for (int x = 0; x < FACE; x++) if (P.face[(y * FACE + x) * 4 + 3] >= 64) { if (x < a) a = x; if (x > b) b = x; }
    if (b < 0) return;
    const int n = (int)(FACE_U * P.k + .5f), x0 = (int)(P.ox + (HERO.x + HERO.w / 2) * P.k - (float)(a + b + 1) / 2 * (float)n / FACE + .5f), y0 = (int)(P.oy + (HERO.y + HERO.h - EDGE) * P.k + .5f) - n;
    const float s = (float)FACE / (float)n, f = s > 1 ? s / 2 : .5f;
    const float l = P.ox + (HERO.x + EDGE) * P.k, w = P.ox + (HERO.x + HERO.w - EDGE) * P.k, h = P.oy + (HERO.y + HERO.h - EDGE) * P.k, r = ROUND * P.k;
    for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
        if (x0 + i < 0 || y0 + j < 0 || x0 + i >= c->w || y0 + j >= c->h) continue;
        /* how much of the pixel lies inside the frame, with its round corners */
        const float px = (float)(x0 + i) + .5f, py = (float)(y0 + j) + .5f, dx = fmaxf(fmaxf(l + r - px, px - (w - r)), 0), dy = fmaxf(py - (h - r), 0);
        const float in = fminf(r + .5f - sqrtf(dx * dx + dy * dy), 1);
        if (in <= 0) continue;
        const float u = ((float)i + .5f) * s, v = ((float)j + .5f) * s;
        float sum[4] = {0}, all = 0;
        for (int q = (int)floorf(v - f); (float)q < v + f; q++) for (int p = (int)floorf(u - f); (float)p < u + f; p++) {
            const float g = (fminf(u + f, (float)p + 1) - fmaxf(u - f, (float)p)) * (fminf(v + f, (float)q + 1) - fmaxf(v - f, (float)q));
            all += g;
            if (p < 0 || p >= FACE || q >= FACE) continue;  /* beside the picture: see-through */
            const uint8_t *t = P.face + ((q < 0 ? 0 : q) * FACE + p) * 4;
            const float m = in * g * (float)t[3] / 255;
            for (int k = 0; k < 3; k++) sum[k] += m * (float)t[k];
            sum[3] += m;
        }
        uint8_t *o = c->px + ((size_t)(y0 + j) * (size_t)c->w + (size_t)(x0 + i)) * 4;
        for (int k = 0; k < 3 && all > 0; k++) o[k] = (uint8_t)(((float)o[k] * (all - sum[3]) + sum[k]) / all + .5f);
    }
}
static void command(int i, uint32_t c) {
    const char *const s = i == C_SPACE ? P.w->space : i == C_DELETE ? P.w->del : i == C_RESET ? word(492, P.w->reset) : word(112, P.w->accept);
    const float x = cmd_x(), y = cmd_y(i), room = KEYS.x + KEYS.w - 34 - x;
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
    if (P.small >= 0) small_portrait(c);
    else if (P.face) portrait(c);
    else if (P.has_hero) figure(c);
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
        float x = cmd_x(), y = cmd_y(P.col == COLS ? P.row : 0);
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
