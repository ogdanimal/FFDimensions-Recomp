/* winfit-test.c (W 12-13): unit test of src/host/winfit.h, the windowed size / position fit.
 *   cc -O1 -Wall -Werror -o /tmp/winfit-test tools/win/winfit-test.c && /tmp/winfit-test   (tools/win/wincheck.sh runs it) */
#include "../../src/host/winfit.h"
#include <stdio.h>

static int fails;
static void check2(const char *name, winfit_rect u, const winfit_rect *all, int nall, int l, int t, int r, int b, winfit_rect in, winfit_rect want,
                   int want_changed) {
    winfit_rect c = in;
    int ch = winfit(u, l, t, r, b, winfit_title_reachable(all, nall, l, t, r, in), &c);
    int ok = ch == want_changed && c.x == want.x && c.y == want.y && c.w == want.w && c.h == want.h;
    /* every changed window must lie inside the usable area with its borders (unless the minimum size wins) */
    if (ok && ch && c.w > WINFIT_MIN && c.h > WINFIT_MIN)
        ok = c.x - l >= u.x && c.y - t >= u.y && c.x + c.w + r <= u.x + u.w && c.y + c.h + b <= u.y + u.h;
    printf("%s %s: %dx%d at %d,%d -> %dx%d at %d,%d (changed %d)\n", ok ? "PASS" : "FAIL", name, in.w, in.h, in.x, in.y, c.w, c.h, c.x, c.y, ch);
    fails += !ok;
}
static void check(const char *name, winfit_rect u, int l, int t, int r, int b, winfit_rect in, winfit_rect want, int want_changed) {
    check2(name, u, NULL, 0, l, t, r, b, in, want, want_changed);
}

int main(void) {
    /* the owner's case (measured 12-13): 4K at 150 %, taskbar 72 px, borders l 11 t 45 r 11 b 11, saved 3840x2160 centred by SDL at 0,0 */
    winfit_rect k4 = {0, 0, 3840, 2088};
    check("4k-150-saved-3840x2160", k4, 11, 45, 11, 11, (winfit_rect){0, 0, 3840, 2160}, (winfit_rect){11, 45, 3818, 2032}, 1);
    check("4k-150-3200x1800-fits", k4, 11, 45, 11, 11, (winfit_rect){320, 144, 3200, 1800}, (winfit_rect){320, 144, 3200, 1800}, 0);
    check("width-only-too-big", k4, 11, 45, 11, 11, (winfit_rect){0, 600, 3840, 1080}, (winfit_rect){11, 521, 3818, 1080}, 1);
    /* fits, but the title bar is above the usable top: moved down only */
    check("title-above-top", (winfit_rect){0, 0, 1920, 1040}, 8, 31, 8, 8, (winfit_rect){100, 10, 1280, 720}, (winfit_rect){100, 31, 1280, 720}, 1);
    /* partly off a side but the title bar is reachable: left alone (a window the user dragged there) */
    check("dragged-off-left", (winfit_rect){0, 0, 1920, 1040}, 8, 31, 8, 8, (winfit_rect){-600, 200, 1280, 720}, (winfit_rect){-600, 200, 1280, 720}, 0);
    /* DPI change 100 % -> 150 %: a window that just fitted with the 100 % borders (t 31, l / r / b 8) no longer does with t 45 / 11 */
    winfit_rect hd = {0, 0, 1920, 1040};
    check("dpi-100-fits", hd, 8, 31, 8, 8, (winfit_rect){8, 31, 1904, 1001}, (winfit_rect){8, 31, 1904, 1001}, 0);
    check("dpi-150-shrinks", hd, 11, 45, 11, 11, (winfit_rect){8, 31, 1904, 1001}, (winfit_rect){11, 45, 1898, 984}, 1);
    /* a second display left of the primary (negative coordinates), the taskbar not on it */
    check("left-display", (winfit_rect){-2560, 0, 2560, 1440}, 8, 31, 8, 8, (winfit_rect){-2560, 0, 3000, 1600}, (winfit_rect){-2552, 31, 2544, 1401}, 1);
    /* a taskbar at the top: the usable area starts lower */
    check("top-taskbar", (winfit_rect){0, 48, 1920, 1032}, 8, 31, 8, 8, (winfit_rect){0, 0, 1920, 1080}, (winfit_rect){8, 79, 1904, 993}, 1);
    /* no borders known (Wayland / no window manager): the client alone fits */
    check("no-borders", (winfit_rect){0, 0, 1920, 1080}, 0, 0, 0, 0, (winfit_rect){0, 0, 3840, 2160}, (winfit_rect){0, 0, 1920, 1080}, 1);
    /* a tiny usable area: never below WINFIT_MIN */
    check("tiny-display", (winfit_rect){0, 0, 100, 100}, 8, 31, 8, 8, (winfit_rect){0, 0, 1280, 720}, (winfit_rect){8, 31, 160, 160}, 1);
    /* Fable N6: stacked displays. B above A: a title bar above A's top but on B can be grabbed there: left alone */
    winfit_rect a = {0, 0, 1920, 1040}, ab[1] = {{0, -1080, 1920, 1080}}, ab_side[1] = {{1920, -1080, 1920, 1080}};  /* the OTHER displays */
    check2("stacked-title-on-display-above", a, ab, 1, 8, 31, 8, 8, (winfit_rect){100, 10, 1280, 720}, (winfit_rect){100, 10, 1280, 720}, 0);
    /* the display above is off to the side: the title bar is on no display: moved down as before */
    check2("stacked-title-on-no-display", a, ab_side, 1, 8, 31, 8, 8, (winfit_rect){100, 10, 1280, 720}, (winfit_rect){100, 31, 1280, 720}, 1);
    /* only 10 of 31 px of the bar on the display above (less than half; the rest on A, where the v0.1.2 rule applies): moved down */
    check2("stacked-title-mostly-off", a, ab, 1, 8, 31, 8, 8, (winfit_rect){100, 21, 1280, 720},
           (winfit_rect){100, 31, 1280, 720}, 1);
    /* too big still shrinks and centres on its own display, whatever the display above */
    check2("stacked-too-big", a, ab, 1, 8, 31, 8, 8, (winfit_rect){0, 0, 1920, 1080}, (winfit_rect){8, 31, 1904, 1001}, 1);
    printf("%s: %d failed\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
