/* dlgfaces.c: who speaks in a field message, and that speaker's picture (dlgfaces.h). */
#include "dlgfaces.h"
#include "portraits.h"
#include "softface.h"
#include "pixpack.h"
#include "../gfx/gl1.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void rt_log(const char *fmt, ...);  /* each engine defines it */
int ctrlui_active(void);
void ctrlui_window_fill(int cui, int h, uint32_t *out, int n);  /* runtime.h */

enum { NAME_MAX_ = 48, ENTRIES_MAX = 8192 };
static char (*g_name)[NAME_MAX_];  /* the English speaker name of each entry of the story file in use; "" = none (or too long to be one) */
static int g_n;

/* Eduardo is a frog until the fourth chapter's kiss: party member 11 there, 19 as a man. His name is the same in both, so the lines tell: these nine
 * of that chapter's file. The file is known by them, all nine are his (no other story file has that) */
static const short k_frog[] = {364, 367, 370, 372, 374, 377, 500, 511, 519};
enum { FROGS = sizeof k_frog / sizeof k_frog[0], FROG_MEMBER = 11 };
static int g_frog;

static int frog_line(int entry) {
    for (int i = 0; g_frog && i < FROGS; i++)
        if (k_frog[i] == entry) return 1;
    return 0;
}

int dlgfaces_on(void) { return g_talk.face != TALK_FACE_OFF && portraits_dir() != NULL; }

void dlgfaces_table(const uint8_t *t, size_t limit, int per, int nlang) {
    if (!t || limit < 2 || per < 2 || per > 8 || nlang < 2 || nlang > 16) return;
    const int count = (t[0] << 8) | t[1];
    if (count < 1 || count > ENTRIES_MAX) return;
    char (*nm)[NAME_MAX_] = calloc((size_t)count, NAME_MAX_);
    if (!nm) return;
    size_t r = 2;
    int named = 0;
    for (int e = 0; e < count; e++)
        for (int l = 0; l < nlang; l++)
            for (int s = 0; s < per; s++) {
                if (r + 2 > limit) { free(nm); return; }
                const size_t n = ((size_t)t[r] << 8) | t[r + 1];
                if (r + 2 + n + 1 > limit) { free(nm); return; }
                if (l == 1 && s == 1 && n > 0 && n < NAME_MAX_ && !memchr(t + r + 2, 0, n)) { memcpy(nm[e], t + r + 2, n); named++; }
                r += n + 3;
            }
    free(g_name);
    g_name = nm;
    g_n = count;
    g_frog = 1;
    for (int i = 0; i < FROGS; i++) g_frog &= k_frog[i] < count && !strcmp(nm[k_frog[i]], "Eduardo");
    rt_log("dlgfaces: story file of %d entries, %d with a speaker%s\n", count, named, g_frog ? ", Eduardo's lines as a frog" : "");
}

/* "<chaN>" and nothing else: N, else -1 */
static int member_of(const char *s) {
    if (strncmp(s, "<cha", 4)) return -1;
    int v = 0, k = 4;
    for (; s[k] >= '0' && s[k] <= '9' && k < 7; k++) v = v * 10 + (s[k] - '0');
    return k > 4 && s[k] == '>' && !s[k + 1] ? v : -1;
}

/* speakers.txt of the pictures' folder: the file of that name ("Name=file.png", one a line; '#' starts a note); 1 = found */
static int speaker_file(const char *name, char *out, size_t n) {
    const char *dir = portraits_dir();
    char path[1100], line[256];
    if (!dir || snprintf(path, sizeof path, "%s/speakers.txt", dir) >= (int)sizeof path) return 0;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    int found = 0;
    const size_t ln = strlen(name);
    for (int k = 0; !found && k < 256 && fgets(line, sizeof line, f); k++) {
        size_t m = strlen(line);
        while (m && (line[m - 1] == '\n' || line[m - 1] == '\r' || line[m - 1] == ' ')) line[--m] = 0;
        if (line[0] == '#' || m <= ln + 1 || line[ln] != '=' || memcmp(line, name, ln)) continue;
        found = snprintf(out, n, "%s", line + ln + 1) < (int)n;
    }
    fclose(f);
    return found;
}

/* a speaker the story calls by a second name, and the pack's list may not have it (it counts first) */
static const char *other_name(const char *s) {
    return !strcmp(s, "Freyr") ? "<cha10>" : !strcmp(s, "Dark Knight") ? "<cha12>" : NULL;  /* "Gramps"; Graham before he says who he is */
}

int dlgfaces_file(int entry, const char *name, char *out, size_t n) {
    if (!out || n < 16) return 0;
    out[0] = 0;
    if (!dlgfaces_on()) return 0;
    if (!name) name = entry >= 0 && entry < g_n && g_name ? g_name[entry] : "";
    if (frog_line(entry) && !strcmp(name, "Eduardo") && portraits_tex(FROG_MEMBER)) {
        snprintf(out, n, "member-%02d.png", FROG_MEMBER);
        return 1;
    }
    if (!*name || strchr(name, '=') || name[0] == '#') return 0;
    int w = 0, h = 0;
    int m = member_of(name);
    const char *const other = m < 0 ? other_name(name) : NULL;
    if (m < 0 && speaker_file(name, out, n)) {
        if (portraits_file(out, &w, &h) && w == h) return 1;
        out[0] = 0;
        return 0;
    }
    out[0] = 0;
    if (other) m = member_of(other);
    if (m >= 0) {
        if (m > 99 || !portraits_tex(m)) return 0;  /* (member-NN.png, 160 x 160: the menus' rule) */
        snprintf(out, n, "member-%02d.png", m);
        return 1;
    }
    return 0;
}

void dlgfaces_draw(const char *file, float win_x, const talk_face_t *f, const talk_box_t *b, int bottom) {
    soft_face_t s;
    int16_t thick[8][5];
    const int soft = talk_soft(&s, f, b, bottom, pixpack_thick_rects(thick) ? 6 : 4);
    if (soft && s.win_x >= 0) ctrlui_window_fill(ctrlui_active(), b->h, s.fill, SOFT_ROWS);
    const uint32_t t = soft ? portraits_file_soft(file, &s) : portraits_file(file, NULL, NULL);
    if (t && f->size) gl1_host_quad(t, win_x + (float)f->x, f->y, (float)f->size, (float)f->size, 1, 1, 1, 1);
}
