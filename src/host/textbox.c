/* Name entry text box for the window host: the desktop stand-in for MainActivity.createEditText's
 * AlertDialog (an EditText limited to max_len UTF-16 units, OK and Cancel; a tap outside cancels).
 * SDL-free: main_sdl.c feeds it text, keys and clicks, and it draws itself with gl1_overlay_rgba.
 *
 * On-screen keyboard for gamepads (docs/NOTES.md "Gamepad UI"): a 10 x 3 grid of characters in three pages
 * (ABC, abc, 123 + punctuation), in Japanese two 10 x 5 kana pages first, and a row of keys (page, Space, Del, Cancel, OK),
 * labelled in the game's language. While the box is open padui sends
 * every button here (padui_modal): d-pad / stick move (wrapping), A presses the key, X deletes, B cancels, Start
 * accepts, L / R change the page. Typing on a keyboard still works (SDL text input); arrows move the grid cursor,
 * Enter accepts, Esc cancels. Clicks press keys too. */
#include "textbox.h"

#include "../gfx/gl1.h"
#include "overlay.h"
#include "../runtime/runtime.h"
#include "../runtime/font.h"
#include "../runtime/fourjob.h"  /* FJ_CODE_SIZE */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int g_open, g_max, g_fresh;  /* fresh: the default is still selected, the first key replaces it */
static int g_page, g_row, g_col, g_fcol;   /* keyboard cursor: rows 0..2 characters, row 3 = function keys (g_fcol) */
static char g_text[256];
static int g_px, g_py, g_pw, g_ph;          /* panel in window pixels (last draw) */
static int g_win_w, g_win_h;                /* .. and the window */
static void (*g_done)(const char *);  /* a run code is typed (textbox_open_code): g_text = its up to 44 characters without the dashes */
const textbox_page_t *textbox_page;
static int g_paged;                         /* 1: the naming page is shown instead of the box; 2: it is done and stays until the game has left the scene */
static int g_ok[4], g_cancel[4];            /* button rects x, y, w, h (last draw) */

void textbox_key(int key);
#define utf8_len ov_utf8_len

/* length in UTF-16 units, as Android's LengthFilter counts */
static int utf16_units(const char *s) {
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p += utf8_len(*p)) n += utf8_len(*p) == 4 ? 2 : 1;
    return n;
}

enum { CODE_CHARS = 44 };  /* FJ_CODE_CHARS (runtime/fourjob.h) */
static void code_show(char *o, size_t n) {  /* g_text as it is drawn and handed over */
    size_t k = (size_t)snprintf(o, n, "FFD-");
    for (size_t i = 0; g_text[i] && k + 2 < n; i++) { if (i && i % 4 == 0) o[k++] = '-'; o[k++] = g_text[i]; }
    o[k] = 0;
}
static void code_input(const char *t) {
    for (; *t; t++) {
        char ch = *t >= 'a' && *t <= 'z' ? (char)(*t - 32) : *t;
        if (ch == 'O') ch = '0'; else if (ch == 'I' || ch == 'L') ch = '1';
        if ((ch == '-' || ch == ' ') && !strcmp(g_text, "FFD")) { g_text[0] = 0; continue; }  /* the beginning typed out */
        size_t n = strlen(g_text);
        if (n < CODE_CHARS && ch && strchr("0123456789ABCDEFGHJKMNPQRSTVWXYZ", ch)) { g_text[n] = ch; g_text[n + 1] = 0; }
    }
}
void textbox_open_code(const char *def, void (*done)(const char *)) {
    g_text[0] = 0; g_fresh = 0; g_max = CODE_CHARS; g_open = 1; g_done = done;
    g_page = g_row = g_col = 0; g_fcol = 2;
    if (def) code_input(def);
}
void textbox_open(const char *def, int max_len) {
    g_done = NULL;
    snprintf(g_text, sizeof g_text, "%s", def ? def : "");
    g_max = max_len > 0 ? max_len : 6;
    g_open = 1;
    g_fresh = g_text[0] != 0;
    g_page = g_row = g_col = g_fcol = 0;
    padui_modal = textbox_pad;
    g_paged = textbox_page && textbox_page->open();
}

int textbox_active(void) { return g_open; }
int textbox_paged(void) { return g_open && g_paged; }
const char *textbox_text(void) { return g_text; }
void textbox_set(const char *t) { snprintf(g_text, sizeof g_text, "%s", t); g_fresh = g_text[0] != 0; }
static int blank(void) {  /* nothing to see: no name (the game itself refuses only an empty one) */
    for (const char *p = g_text; *p; )
        if (*p == ' ') p++;
        else if (!strncmp(p, "\xc2\xa0", 2)) p += 2;
        else if (!strncmp(p, "\xe3\x80\x80", 3)) p += 3;
        else return 0;
    return 1;
}

void textbox_input(const char *utf8) {
    if (!g_open || g_paged == 2) return;
    if (g_done) { code_input(utf8); return; }
    int typed = 0, no = 0;
    if (!g_paged && g_fresh && *utf8) { g_text[0] = 0; g_fresh = 0; }
    for (const unsigned char *p = (const unsigned char *)utf8; *p;) {
        int n = utf8_len(*p);
        if (*p < 0x20 || (int)strnlen((const char *)p, (size_t)n) < n) { p += strnlen((const char *)p, (size_t)n); continue; }  /* controls; a cut sequence: never past the text's end */
        char ch[5] = {0};
        memcpy(ch, p, (size_t)n);
        p += n;
        if (g_paged && !font_has(ch, n)) { no = 1; continue; }  /* no font has it: the game would show an empty box */
        if (g_paged && g_fresh) { g_text[0] = 0; g_fresh = 0; }
        if (utf16_units(g_text) + utf16_units(ch) > g_max || strlen(g_text) + (size_t)n >= sizeof g_text) { no = 1; continue; }
        strcat(g_text, ch);
        typed = 1;
    }
    if (g_paged && (typed || no)) padui_sound(typed ? 1 : 3);
}

static void finish(int ok) {
    if (g_paged) {  /* the page has one Accept: the game gets the name, then its own Accept (padui.c); the page stays until the game has left the scene */
        if (g_paged == 2 || !ok) return;
        if (blank()) { padui_sound(3); return; }
        g_paged = 2;
        jni_edit_close(g_text);
        padui_name_accept();
        return;
    }
    g_open = 0;
    if (g_done) {
        void (*d)(const char *) = g_done;
        char t[FJ_CODE_SIZE];
        code_show(t, sizeof t);
        g_done = NULL;
        d(ok ? t : NULL);
        return;
    }
    padui_modal = NULL;
    jni_edit_close(ok ? g_text : NULL);
}

/* ------------------------------------------------------------------ on-screen keyboard */
/* Pages: rows of KB_COLS characters (UTF-8, one key each). Japanese gets hiragana and katakana pages first (gojuon order, a column
 * per consonant, a row per vowel); their last column holds two modifier keys that change the last typed character: KEY_DAKU cycles
 * base -> dakuten -> handakuten (ka -> ga, ha -> ba -> pa, u -> vu) and KEY_SMALL toggles the small form (a i u e o tsu ya yu yo wa).
 * The language is the game's (font_language), so labels and kana draw in the game's own font. */
#define KB_COLS 10
#define KB_MAXROWS 5
#define KEY_DAKU "\x01"
#define KEY_SMALL "\x02"
typedef struct { const char *name; int rows; const char *row[KB_MAXROWS]; } kb_page;
static const kb_page k_latin[3] = {
    {"ABC", 3, {"ABCDEFGHIJ", "KLMNOPQRST", "UVWXYZ.,-'"}},
    {"abc", 3, {"abcdefghij", "klmnopqrst", "uvwxyz.,-'"}},
    {"123", 3, {"1234567890", "!?&#%+*/=:", "()<>\"~_@;$"}},
};
static const kb_page k_code = {"", 4, {"01234567", "89ABCDEF", "GHJKMNPQ", "RSTVWXYZ"}};
static const kb_page k_kana[2] = {
    {"\u304b\u306a", 5, {"\u3042\u304b\u3055\u305f\u306a\u306f\u307e\u3084\u3089\u308f", "\u3044\u304d\u3057\u3061\u306b\u3072\u307f\u3086\u308a\u3092",
                   "\u3046\u304f\u3059\u3064\u306c\u3075\u3080\u3088\u308b\u3093", "\u3048\u3051\u305b\u3066\u306d\u3078\u3081\u30fc\u308c" KEY_DAKU,
                   "\u304a\u3053\u305d\u3068\u306e\u307b\u3082\u30fb\u308d" KEY_SMALL}},
    {"\u30ab\u30ca", 5, {"\u30a2\u30ab\u30b5\u30bf\u30ca\u30cf\u30de\u30e4\u30e9\u30ef", "\u30a4\u30ad\u30b7\u30c1\u30cb\u30d2\u30df\u30e6\u30ea\u30f2",
                   "\u30a6\u30af\u30b9\u30c4\u30cc\u30d5\u30e0\u30e8\u30eb\u30f3", "\u30a8\u30b1\u30bb\u30c6\u30cd\u30d8\u30e1\u30fc\u30ec" KEY_DAKU,
                   "\u30aa\u30b3\u30bd\u30c8\u30ce\u30db\u30e2\u30fb\u30ed" KEY_SMALL}},
};
enum { FK_PAGE, FK_SPACE, FK_DEL, FK_CANCEL, FK_OK, FK_COUNT };

/* labels in the game's language: hint line (after "n/max") and the Space / Del / Cancel / OK keys */
typedef struct { int lang; const char *hint; const char *fk[FK_COUNT]; } kb_text;
static const kb_text k_text[] = {
    {1, "A type  X delete  L/R page  Start OK  B cancel", {"", "Space", "Del", "Cancel", "OK"}},
    {0, "A \u5165\u529b  X \u524a\u9664  L/R \u30da\u30fc\u30b8  Start \u6c7a\u5b9a  B \u30ad\u30e3\u30f3\u30bb\u30eb",
        {"", "\u30b9\u30da\u30fc\u30b9", "\u524a\u9664", "\u30ad\u30e3\u30f3\u30bb\u30eb", "\u6c7a\u5b9a"}},
    {2, "A saisir  X effacer  L/R page  Start OK  B annuler", {"", "Espace", "Suppr.", "Annuler", "OK"}},
    {6, "A \u8f93\u5165  X \u5220\u9664  L/R \u7ffb\u9875  Start \u786e\u5b9a  B \u53d6\u6d88", {"", "\u7a7a\u683c", "\u5220\u9664", "\u53d6\u6d88", "\u786e\u5b9a"}},
    {7, "A \u8f38\u5165  X \u522a\u9664  L/R \u7ffb\u9801  Start \u78ba\u5b9a  B \u53d6\u6d88", {"", "\u7a7a\u683c", "\u522a\u9664", "\u53d6\u6d88", "\u78ba\u5b9a"}},
    {8, "A \uc785\ub825  X \uc0ad\uc81c  L/R \ud398\uc774\uc9c0  Start \ud655\uc778  B \ucde8\uc18c", {"", "\uc2a4\ud398\uc774\uc2a4", "\uc0ad\uc81c", "\ucde8\uc18c", "\ud655\uc778"}},
};
static const kb_text *kb_txt(void) {
    for (size_t i = 0; i < sizeof k_text / sizeof k_text[0]; i++) if (k_text[i].lang == font_language) return &k_text[i];
    return &k_text[0];
}
static int kb_cols(void) { return g_done ? 8 : KB_COLS; }
static int kb_fk0(void) { return g_done ? FK_DEL : 0; }  /* a code: no page and space keys */
static int kb_npages(void) { return g_done ? 1 : font_language == 0 ? 5 : 3; }
static const kb_page *kb_pg(int i) { return g_done ? &k_code : font_language == 0 ? (i < 2 ? &k_kana[i] : &k_latin[i - 2]) : &k_latin[i]; }
static int kb_maxrows(void) { return g_done ? 4 : font_language == 0 ? 5 : 3; }
static int kb_rows(void) { return kb_pg(g_page)->rows; }

/* key (row, col) of the current page as a UTF-8 string */
static void kb_key(int row, int col, char out[8]) {
    const unsigned char *p = (const unsigned char *)kb_pg(g_page)->row[row];
    for (int c = 0; c < col && *p; c++) p += utf8_len(*p);
    int n = *p ? utf8_len(*p) : 0;
    memcpy(out, p, (size_t)n); out[n] = 0;
}
static const char *kb_label(const char *key) {
    if (!strcmp(key, KEY_DAKU)) return "\u309b\u309c";
    if (!strcmp(key, KEY_SMALL)) return "\u5c0f";
    return key;
}
static int g_key_rect[KB_MAXROWS + 1][KB_COLS][4];  /* window pixels (last draw); row rows() = function keys */

static void kb_type(const char *ch) { textbox_input(ch); }

static int in_set(unsigned cp, const unsigned *set, int n) { for (int i = 0; i < n; i++) if (set[i] == cp) return 1; return 0; }
/* change the last typed kana: dakuten / handakuten cycle or small form; anything else is left alone */
static int kb_modify(int small) {
    static const unsigned daku[] = {0x304b, 0x304d, 0x304f, 0x3051, 0x3053, 0x3055, 0x3057, 0x3059, 0x305b, 0x305d,
                                    0x305f, 0x3061, 0x3064, 0x3066, 0x3068};                      /* ka..ko sa..so ta chi tsu te to */
    static const unsigned han[] = {0x306f, 0x3072, 0x3075, 0x3078, 0x307b};                       /* ha hi fu he ho */
    static const unsigned sm[] = {0x3042, 0x3044, 0x3046, 0x3048, 0x304a, 0x3064, 0x3084, 0x3086, 0x3088, 0x308f};  /* a i u e o tsu ya yu yo wa */
    if (g_fresh) return 0;
    size_t n = strlen(g_text);
    if (n < 3) return 0;
    unsigned char *q = (unsigned char *)g_text + n - 3;
    if ((q[0] & 0xF0) != 0xE0) return 0;
    unsigned cp = (unsigned)(q[0] & 0x0F) << 12 | (unsigned)(q[1] & 0x3F) << 6 | (q[2] & 0x3F), h = cp, kata = 0;
    if (cp >= 0x30a1 && cp <= 0x30f6) { h = cp - 0x60; kata = 0x60; }
    if (h < 0x3041 || h > 0x3096) return 0;
    unsigned r = h;
    if (small) {
        if (in_set(h, sm, 10)) r = h - 1;
        else if (in_set(h + 1, sm, 10)) r = h + 1;
    } else {
        if (in_set(h, daku, 15) || in_set(h, han, 5)) r = h + 1;
        else if (in_set(h - 1, daku, 15)) r = h - 1;
        else if (in_set(h - 1, han, 5)) r = h + 1;
        else if (h >= 2 && in_set(h - 2, han, 5)) r = h - 2;
        else if (h == 0x3046) r = 0x3094;
        else if (h == 0x3094) r = 0x3046;
    }
    if (r == h) return 0;
    r += kata;
    q[0] = (unsigned char)(0xE0 | r >> 12); q[1] = (unsigned char)(0x80 | ((r >> 6) & 0x3F)); q[2] = (unsigned char)(0x80 | (r & 0x3F));
    return 1;
}

int textbox_modify(int small) { return kb_modify(small); }

static void kb_set_page(int page) {
    int fn = g_row == kb_rows();
    g_page = page;
    if (fn) g_row = kb_rows();
    else if (g_row >= kb_rows()) g_row = kb_rows() - 1;
}

static void kb_press(int row, int col) {
    if (row < kb_rows()) {
        char ch[8];
        kb_key(row, col, ch);
        if (!strcmp(ch, KEY_DAKU)) kb_modify(0);
        else if (!strcmp(ch, KEY_SMALL)) kb_modify(1);
        else if (ch[0]) kb_type(ch);
        return;
    }
    switch (col) {
    case FK_PAGE: kb_set_page((g_page + 1) % kb_npages()); break;
    case FK_SPACE: kb_type(" "); break;
    case FK_DEL: textbox_key(TEXTBOX_BACKSPACE); break;
    case FK_CANCEL: finish(0); break;
    default: finish(1); break;
    }
}

/* padui_modal: one call per button pulse (directions auto-repeat in padui) */
void textbox_pad(int b) {
    if (!g_open || g_paged == 2) return;
    if (g_paged) { textbox_page->pad(b); return; }
    switch (b) {
    case PB_UP: case PB_DOWN: {
        int n = kb_rows();
        if (g_row == n) g_col = g_done ? (g_fcol - FK_DEL) * 3 : g_fcol * 2;
        g_row = (g_row + (b == PB_UP ? n : 1)) % (n + 1);
        if (g_row == n) g_fcol = g_done ? FK_DEL + g_col * 3 / 8 : g_col / 2;
        break;
    }
    case PB_LEFT: case PB_RIGHT: {
        int d = b == PB_LEFT ? -1 : 1;
        if (g_row == kb_rows()) g_fcol = kb_fk0() + (g_fcol - kb_fk0() + d + FK_COUNT - kb_fk0()) % (FK_COUNT - kb_fk0());
        else g_col = (g_col + d + kb_cols()) % kb_cols();
        break;
    }
    case PB_A: kb_press(g_row, g_row == kb_rows() ? g_fcol : g_col); break;
    case PB_B: finish(0); break;
    case PB_X: textbox_key(TEXTBOX_BACKSPACE); break;
    case PB_START: finish(1); break;
    case PB_L: kb_set_page((g_page + kb_npages() - 1) % kb_npages()); break;
    case PB_R: kb_set_page((g_page + 1) % kb_npages()); break;
    default: break;
    }
}

void textbox_key(int key) {
    if (!g_open || g_paged == 2) return;
    if (g_paged && key == TEXTBOX_BACKSPACE) { padui_sound(g_text[0] ? 1 : 3); g_fresh = 0; }  /* one letter, of the default name too */
    if (key == TEXTBOX_PAGE) { if (g_paged) textbox_page->pad(PB_R); }
    else if (key == TEXTBOX_BACKSPACE && g_fresh) { g_text[0] = 0; g_fresh = 0; }
    else if (key == TEXTBOX_BACKSPACE) {
        size_t n = strlen(g_text);
        while (n > 0 && ((unsigned char)g_text[n - 1] & 0xC0) == 0x80) n--;  /* continuation bytes */
        if (n > 0) n--;
        g_text[n] = 0;
    } else if (key == TEXTBOX_ENTER) finish(1);
    else if (key == TEXTBOX_CANCEL) finish(0);
}

static int inside(const int r[4], float x, float y) { return x >= r[0] && x < r[0] + r[2] && y >= r[1] && y < r[1] + r[3]; }

void textbox_click(float x, float y) {
    if (!g_open || g_paged == 2) return;
    if (g_paged) { textbox_page->click(x, y); return; }
    int n = kb_rows();
    for (int r = 0; r <= n; r++)
        for (int c = r == n ? kb_fk0() : 0; c < (r == n ? FK_COUNT : kb_cols()); c++)
            if (inside(g_key_rect[r][c], x, y)) {
                g_row = r;
                if (r == n) g_fcol = c; else g_col = c;
                kb_press(r, c);
                return;
            }
    if (inside(g_ok, x, y)) finish(1);
    else if (inside(g_cancel, x, y)) finish(0);
    else if (x < g_px || y < g_py || x >= g_px + g_pw || y >= g_py + g_ph) finish(0);  /* outside: Android cancels */
}

/* Android's overlay asks (UI thread; the places of the last draw): is a letter or a button of the open box at x, y (0..1 of the window)? A tap there is the
 * box's, whatever control lies on it. -1 = the box is not open */
int textbox_key_at(float x, float y) {
    if (!g_open || g_paged) return -1;
    for (int r = 0; r <= KB_MAXROWS; r++)
        for (int c = 0; c < KB_COLS; c++)
            if (inside(g_key_rect[r][c], x * (float)g_win_w, y * (float)g_win_h)) return 1;
    return 0;
}

/* ------------------------------------------------------------------ drawing */
static ov_canvas g_cv;
static void fill(int x, int y, int w, int h, uint32_t rgba) { ov_fill(&g_cv, x, y, w, h, rgba); }
static int text(int x, int y, float size, const char *s, uint8_t r, uint8_t g, uint8_t b) {
    return ov_text(&g_cv, x, y, size, s, (uint32_t)r | (uint32_t)g << 8 | (uint32_t)b << 16);
}
#define text_width ov_text_width
#define font_height ov_font_height

static void key_box(int r[4], int x, int y, int w, int h, float size, const char *label, int focus) {
    r[0] = g_px + x; r[1] = g_py + y; r[2] = w; r[3] = h;
    fill(x, y, w, h, focus ? 0xffa06a48u : 0xff5a3e30u);
    if (focus) {  /* light frame, as padui's focus frame */
        int t = h / 16 > 2 ? h / 16 : 2;
        fill(x, y, w, t, 0xffe1f5faU); fill(x, y + h - t, w, t, 0xffe1f5faU);
        fill(x, y, t, h, 0xffe1f5faU); fill(x + w - t, y, t, h, 0xffe1f5faU);
    }
    int tw = text_width(size, label);
    text(x + (w - tw) / 2, y + (h - font_height(size)) / 2, size, label, 255, 255, 255);
}

/* walk W16b (controller mode): the hint line "A type  X delete  L/R page  Start OK  B cancel" (each language's own words) is drawn as
 * button glyphs in the live glyph style + the word after each key token; parts are separated by two spaces, the token is the first word */
static void hint_glyphs(int x, int y, float size) {
    char buf[64];
    snprintf(buf, sizeof buf, "%d/%d", utf16_units(g_text), g_max);
    int fh = font_height(size), gh = fh, style = ctrlui_glyph_style();
    x += text(x, y, size, buf, 170, 180, 210) + fh;
    const char *p = kb_txt()->hint;
    while (*p) {
        const char *e = strstr(p, "  "), *sp = strchr(p, ' ');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (!sp || sp > p + n) sp = p + n;
        size_t tl = (size_t)(sp - p);
        int g1 = -1, g2 = -1;
        if (tl == 1 && *p == 'A') g1 = OVG_A;
        else if (tl == 1 && *p == 'X') g1 = OVG_X;
        else if (tl == 1 && *p == 'B') g1 = OVG_B;
        else if (tl == 3 && !strncmp(p, "L/R", 3)) { g1 = OVG_L; g2 = OVG_R; }
        else if (tl == 5 && !strncmp(p, "Start", 5)) g1 = OVG_START;
        if (g2 >= 0 && g_done) { p += n; while (*p == ' ') p++; continue; }  /* one page only */
        if (g1 >= 0) {
            x += ov_glyph(&g_cv, x, y, gh, style, g1) + fh / 6;
            if (g2 >= 0) x += ov_glyph(&g_cv, x, y, gh, style, g2) + fh / 6;
            size_t ln = n > tl ? n - tl - 1 : 0;
            if (ln > sizeof buf - 1) ln = sizeof buf - 1;
            memcpy(buf, sp + (n > tl ? 1 : 0), ln); buf[ln] = 0;
        } else {
            size_t ln = n < sizeof buf - 1 ? n : sizeof buf - 1;
            memcpy(buf, p, ln); buf[ln] = 0;
        }
        x += text(x, y, size, buf, 170, 180, 210) + fh;
        p += n;
        while (*p == ' ') p++;
    }
}

static void page_draw(int w, int h) {
    static int wait;
    wait = g_paged == 2 ? wait + 1 : 0;
    if (padui_name_mode() && wait < 600) { textbox_page->draw(w, h); return; }
    if (g_paged == 1) jni_edit_close(NULL);  /* the scene ended without us */
    g_open = g_paged = wait = 0;
    padui_modal = NULL;
    textbox_page->close();
}
void textbox_draw(int win_w, int win_h, uint32_t frame) {
    if (!g_open) { if (textbox_page && padui_name_soon()) textbox_page->draw(win_w, win_h); return; }  /* (the game's own page is not seen) */
    if (g_paged) { page_draw(win_w, win_h); return; }
    float s = win_h / 720.0f;
    if (win_w / 1280.0f < s) s = win_w / 1280.0f;
    g_win_w = win_w; g_win_h = win_h;
    g_pw = (int)(900 * s); g_ph = (int)((400 + 62 * (kb_maxrows() - 3)) * s);  /* wide enough to hide the game's prompt line */
    g_px = (win_w - g_pw) / 2; g_py = (win_h - g_ph) / 2 + padui_menu_off_px(win_w, win_h);  /* #9: with the name page, moved down */
    ov_begin(&g_cv, g_pw, g_ph, 0xf0302018u);  /* dark navy */
    fill(0, 0, g_pw, (int)(2 * s), 0xffe0e0e0u);
    fill(0, g_ph - (int)(2 * s), g_pw, (int)(2 * s), 0xffe0e0e0u);
    fill(0, 0, (int)(2 * s), g_ph, 0xffe0e0e0u);
    fill(g_pw - (int)(2 * s), 0, (int)(2 * s), g_ph, 0xffe0e0e0u);
    float big = 34 * s, small = 18 * s, keyf = 24 * s;
    int fx = (int)(30 * s), fy = (int)(22 * s), fw = g_pw - (int)(60 * s);
    if (g_fresh) fill(fx, fy, text_width(big, g_text), font_height(big), 0xffb07040u);  /* selected default */
    char code[64];
    if (g_done) { code_show(code, sizeof code); while (big > 10 * s && text_width(big, code) > fw) big -= s; }
    int tw = text(fx, fy, big, g_done ? code : g_text, 255, 255, 255);
    (void)frame;  /* v0.5.0: the caret blinks by the clock (0.5 s), not the frame count (fast at 120-240 Hz) */
    struct timespec now;
    timespec_get(&now, TIME_UTC);
    if ((now.tv_nsec / 500000000) % 2 == 0) fill(fx + tw + (int)(2 * s), fy + (int)(4 * s), (int)(3 * s), font_height(big) - (int)(8 * s), 0xffffffffu);
    fill(fx, fy + font_height(big) + (int)(4 * s), fw, (int)(2 * s), 0xffffffffu);
    char hint[160];
    if (ctrlui_active()) hint_glyphs(fx, fy + font_height(big) + (int)(12 * s), small);  /* walk W16b: button glyphs, not letters */
    else {
        snprintf(hint, sizeof hint, "%d/%d   %s", utf16_units(g_text), g_max, kb_txt()->hint);
        char *lr = strstr(hint, "L/R"), *nx = lr ? strstr(lr, "  ") : NULL;
        if (g_done && nx) memmove(lr, nx + 2, strlen(nx + 2) + 1);  /* one page only */
        text(fx, fy + font_height(big) + (int)(12 * s), small, hint, 170, 180, 210);
    }
    /* character grid */
    int gx = fx, gy = (int)(130 * s), kw = (fw - (kb_cols() - 1) * (int)(6 * s)) / kb_cols(), kh = (int)(56 * s), gap = (int)(6 * s);
    int nr = kb_rows();
    memset(g_key_rect, 0, sizeof g_key_rect);
    for (int r = 0; r < nr; r++)
        for (int c = 0; c < kb_cols(); c++) {
            char ch[8];
            kb_key(r, c, ch);
            key_box(g_key_rect[r][c], gx + c * (kw + gap), gy + r * (kh + gap), kw, kh, keyf, kb_label(ch), g_row == r && g_col == c);
        }
    /* function keys: each two columns wide */
    int fy2 = gy + kb_maxrows() * (kh + gap) + (int)(8 * s), fkw = g_done ? (fw - 4 * gap) / FK_COUNT : 2 * kw + gap;  /* fixed place: pages with fewer rows leave a gap */
    for (int k = kb_fk0(); k < FK_COUNT; k++) {
        const char *label = k == FK_PAGE ? kb_pg((g_page + 1) % kb_npages())->name : kb_txt()->fk[k];
        key_box(g_key_rect[nr][k], gx + (g_done ? k - 1 : k) * (fkw + gap), fy2, fkw, kh, keyf, label, g_row == nr && g_fcol == k);
    }
    /* the old OK / Cancel buttons are the function keys now */
    memcpy(g_ok, g_key_rect[nr][FK_OK], sizeof g_ok);
    memcpy(g_cancel, g_key_rect[nr][FK_CANCEL], sizeof g_cancel);
    gl1_overlay_rgba(g_cv.px, g_pw, g_ph, g_px, g_py);
}
