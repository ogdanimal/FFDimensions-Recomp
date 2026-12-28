/* The choices of the Frame rate row (owner / ORCH 12-26, 0.9.2.2; M), pure: tools/win/ratelist-test.c.
 * In it: the display's rate / 2, / 3, / 4 (rounded, not under 30), which run even on it; the usual ones up to the display's rate; a saved rate that is none of
 * these (shown and chosen, also one this display can't run). From low to high, 0 = Display rate at the end (owner 12-27, 0.9.3; before, the even ones stood first
 * and 240 came right after 60). The help line says which ones are uneven.
 * top = the display's rate in Hz (Android: the highest its modes offer; the system changes the mode for the chosen rate), 0 = unknown: the host then
 * holds to 60 (winopts_frame_hz), so the usual ones up to 60. Which of them are uneven: winopts_rate_every. */
#pragma once
#define RATE_MIN 30
#define RATE_MAX 500       /* settings.ini: more is a typing error */
#define RATE_LIST_MAX 16
static inline int rate_valid(int hz) { return hz == 0 || (hz >= RATE_MIN && hz <= RATE_MAX); }
static inline int rate_list(int out[RATE_LIST_MAX], int top, int saved) {
    static const int usual[] = {240, 165, 144, 120, 90, 60, 30};
    int n = 0;
    for (int i = 0; i < 3 + (int)(sizeof usual / sizeof usual[0]) + 1; i++) {
        const int part = i < 3, last = i == 3 + (int)(sizeof usual / sizeof usual[0]);
        const int r = part ? (2 * top + i + 2) / (2 * (i + 2)) : last ? saved : usual[i - 3];
        if (last ? !rate_valid(r) : r < RATE_MIN || (!part && r > (top > 0 ? top : 60) + 1)) continue;
        int have = 0;
        for (int k = 0; k < n; k++) have |= out[k] == r;
        if (have || !r) continue;  /* (0: at the end) */
        int k = n++;
        for (; k > 0 && out[k - 1] > r; k--) out[k] = out[k - 1];
        out[k] = r;
    }
    out[n++] = 0;
    return n;
}
