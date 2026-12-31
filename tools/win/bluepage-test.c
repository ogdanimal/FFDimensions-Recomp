/* bluepage.c: a click counts where the words stand, also when another page has set its own view since the page was drawn (the update's page is kept as a
 * picture and asked again after "What's new"). Asked is where the painter was told to write each word, not the page's own numbers. SDL's headers only.
 * cc -Ibuild/deps/sdl-src/include -Ibuild/gen -Isrc/runtime -o t tools/win/bluepage-test.c -lm && ./t */
#include <stdlib.h>
#define FFD_TESTHOOKS_H  /* (the build's ffd_testhooks.h is not here) */
static const char *test_getenv(const char *n) { (void)n; return NULL; }
#include "../../src/host/bluepage.c"

ov_clip_t ov_clip;
/* what only the drawing in parts asks for (bp_parts; tools/win/dirty-test.c looks at that) */
Uint64 SDL_GetTicksNS(void) { return 0; }
void *SDL_memset4(void *d, Uint32 v, size_t n) { for (Uint32 *q = d; n--;) *q++ = v; return d; }
const char *remap_dir_key(int d) { (void)d; return NULL; }
SDL_Surface *SDL_CreateSurfaceFrom(int w, int h, SDL_PixelFormat f, void *px, int pitch) { (void)w; (void)h; (void)f; (void)px; (void)pitch; return NULL; }
void SDL_DestroySurface(SDL_Surface *f) { (void)f; }
bool SDL_SaveBMP(SDL_Surface *f, const char *n) { (void)f; (void)n; return false; }
void par_rows(int n, int run, void (*fn)(void *user, int from, int to), void *user) { (void)run; fn(user, 0, n); }
void gl1_rows(void (*par)(int n, int run, void (*fn)(void *user, int from, int to), void *user)) { (void)par; }
int gl1_overlay_rgba_part(const uint8_t *b, int w, int h, int slot, int x0, int y0, int x1, int y1) { (void)b; (void)w; (void)h; (void)slot; (void)x0; (void)y0; (void)x1; (void)y1; return 1; }
void ov_begin(ov_canvas *c, int w, int h, uint32_t col) { (void)c; (void)w; (void)h; (void)col; }
static struct { char s[200]; int x, y, w, h; } W[60];  /* the words of the page, canvas pixels */
static int nw;
int ov_text_width(float z, const char *s) { return (int)(z * (float)strlen(s) / 2); }
int ov_text(ov_canvas *c, int x, int y, float z, const char *s, uint32_t col) {
    (void)c; (void)col;
    if (nw < 60) { snprintf(W[nw].s, sizeof W[nw].s, "%s", s); W[nw].x = x; W[nw].y = y; W[nw].w = ov_text_width(z, s); W[nw++].h = (int)z; }
    return ov_text_width(z, s);
}
int ov_text_ink(float z, const char *s, int *x0, int *y0, int *x1, int *y1) { *x0 = *y0 = 0; *x1 = ov_text_width(z, s); *y1 = (int)z; return 1; }
void ov_fill(ov_canvas *c, int x, int y, int w, int h, uint32_t col) { (void)c; (void)x; (void)y; (void)w; (void)h; (void)col; }
int ov_glyph(ov_canvas *c, int x, int y, int h, int s, int b) { (void)c; (void)x; (void)y; (void)s; (void)b; return h; }
int ov_glyph_raw(ov_canvas *c, int x, int y, int h, int s, int b) { return ov_glyph(c, x, y, h, s, b); }
int ov_glyph_width(int h, int s, int b) { (void)s; (void)b; return h; }
int custom_art_gen(void) { return 0; }
int remap_glyph_pad(int b) { return b; }
const char *remap_glyph_key(int b) { (void)b; return "C"; }
const char *remap_menu_key(void) { return "F1"; }
const char *remap_menu_pad(int s) { (void)s; return "View"; }
int settings_ui_window_key(void) { return 0; }
void settings_ui_window(ov_canvas *c, float k, float ox, float oy, float x, float y, float w, float h) { (void)c; (void)k; (void)ox; (void)oy; (void)x; (void)y; (void)w; (void)h; }
const style_pic_t *style_art(int what) { (void)what; return NULL; }
unsigned style_art_key(void) { return 0; }
void rt_log(const char *f, ...) { (void)f; }

static int bad;
static void ok(int c, const char *what, const char *when) { printf("%s %s%s\n", c ? "PASS" : "FAIL", what, when); bad |= !c; }
static int hit(const char *s, int part) {  /* bp_at on these words: part 0 = the first letter, 1 = the middle, 2 = the last letter */
    for (int i = nw; i-- > 0;) if (!strcmp(W[i].s, s)) return bp_at((float)W[i].x + (part ? (float)(W[i].w * part) / 2 : 0) + (part ? -2 : 2), (float)W[i].y + (float)W[i].h * .6f);
    return -2;
}
static int all(const char *s, int want) { return hit(s, 0) == want && hit(s, 1) == want && hit(s, 2) == want; }

int main(void) {
    static ov_canvas c, other;
    static const struct { int w, h; } S[] = {{1280, 960}, {1280, 720}, {3840, 2160}, {640, 360}};
    static const char *const when[] = {"", ", another page drawn since", ", another size's view since"};
    c.w = c.h = other.w = other.h = 4096; c.px = calloc(4096 * 4096, 4); other.px = calloc(4096 * 4096, 4);
    for (unsigned i = 0; i < sizeof S / sizeof *S; i++) for (int o = 0; o < 3; o++) {
        const float k = fminf((float)S[i].w / 1920, (float)S[i].h / 1080);
        char at[100];
        snprintf(at, sizeof at, ", %d x %d%s", S[i].w, S[i].h, when[o]);
#define PAGE() (nw = 0, bp_view(&c, k, -330 * k, -20 * k))
#define SINCE() (o == 1 ? bp_view(&other, k, 0, 0) : o == 2 ? bp_view(&other, k * 1.7f, 40, 90) : (void)0)
        bp_page_t p = {.title = "A new version", .column = 1, .nbtn = 4, .btn = {"Update", "Open the page", "Skip it", "Later"}, .soft = {"(42 MB)"}};
        bp_line(&p, BP_TEXT, "- one", NULL); bp_line(&p, BP_TEXT, "- two", NULL); bp_line(&p, BP_MORE, "What's new", "(the whole list)"); bp_line(&p, BP_NOTE, "Your saves stay.", NULL);
        PAGE(); bp_draw(&p, 0, 0); SINCE();
        ok(all("Update", 0) && all("Open the page", 1) && all("Skip it", 2) && all("Later", 3), "four buttons below each other", at);
        ok(all("What's new", BP_AT_MORE) && all("(the whole list)", BP_AT_MORE), "\"What's new\"", at);
        ok(hit("A new version", 1) == -1 && hit("- one", 1) == -1 && hit("Your saves stay.", 1) == -1, "no button where there is none", at);
        bp_page_t q = {.title = "Look for updates?", .nbtn = 2, .btn = {"Yes", "No"}};
        PAGE(); bp_draw(&q, 0, 0); SINCE();
        ok(all("Yes", 0) && all("No", 1), "two buttons side by side", at);
        PAGE(); bp_progress_tell("Getting it", "Downloading", "The game starts again.", "Cancel"); SINCE();
        ok(all("Cancel", 0) && hit("Downloading", 1) == -1, "the download's Cancel", at);
        PAGE(); bp_progress_cancel("Getting it", "Downloading", "A note", "Cancel"); SINCE();
        ok(all("Cancel", 0), "the art pack's Cancel", at);
        PAGE(); bp_progress_tell("Getting it", "Restarting", "The game starts again.", NULL); SINCE();
        ok(hit("Restarting", 1) == -1 && bp_at(300, 300) == -1, "no Cancel any more", at);
    }
    free(c.px); free(other.px);
    return bad;
}
