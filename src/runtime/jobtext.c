/* jobtext.h: the texts of the story's job gifts when the jobs come in another order. */
#include "jobtext.h"
#include "savelimit.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void rt_log(const char *fmt, ...);  /* each engine defines it */
int langpack_active(void);
uint8_t *langpack_patch(const uint8_t *t, size_t limit, int per, int nlang, int lang, size_t *out_len);

enum { FIRST = 9, NJOB = 10, NLANG = 6 };
static const struct { uint8_t scn; uint16_t entry; } k_at[NJOB] = {{2, 40}, {3, 352}, {4, 523}, {5, 355}, {6, 397}, {7, 670}, {8, 674}, {9, 672}, {10, 1134}, {10, 1193}};  /* job 9 .. 18: msg<scn>.dat */
typedef struct { uint8_t *s; uint16_t n; } str_t;
static str_t g_text[NJOB][NLANG];
static uint8_t g_now[NJOB];  /* index of the job whose text stands there now */
static int g_on;

static int find(const uint8_t *b, size_t len, int entry, str_t o[NLANG]) {  /* u16 count; per entry and language two strings: u16 length, bytes, 0 */
    if (len < 2 || entry >= (b[0] << 8 | b[1])) return -1;
    size_t at = 2;
    for (int e = 0; e <= entry; e++)
        for (int k = 0; k < NLANG * 2; k++) {
            if (at + 3 > len) return -1;
            const size_t n = (size_t)b[at] << 8 | b[at + 1];
            if (n > len - at - 3) return -1;
            if (e == entry && !(k & 1)) {
                if (!n || !(o[k / 2].s = malloc(n))) return -1;
                memcpy(o[k / 2].s, b + at + 2, n);
                o[k / 2].n = (uint16_t)n;
            }
            at += n + 3;
        }
    return 0;
}
void jobtext_stop(void) {
    for (int j = 0; j < NJOB; j++) for (int l = 0; l < NLANG; l++) { free(g_text[j][l].s); g_text[j][l] = (str_t){0}; }
    g_on = 0;
}
int jobtext_start(const uint8_t now[19], uint8_t *(*read)(void *u, const char *name, size_t *len), void *u) {
    jobtext_stop();
    for (int j = 0; j < NJOB; j++) {
        char name[24];
        size_t len = 0;
        if (now[FIRST + j] < FIRST || now[FIRST + j] >= FIRST + NJOB) return -1;
        g_now[j] = (uint8_t)(now[FIRST + j] - FIRST);
        snprintf(name, sizeof name, "msg%d.dat", k_at[j].scn);
        uint8_t *b = read(u, name, &len);
        const int bad = !b || find(b, len, k_at[j].entry, g_text[j]);
        free(b);
        if (bad) { jobtext_stop(); rt_log("jobtext: the text for job %d is not in %s\n", FIRST + j, name); return -1; }
    }
    g_on = 1;
    return 0;
}

/* limited saving: that page's heading, "Quick save data", becomes "Resume"; two of the game's texts say that Resume deletes the Quick Save. In such a run that is not so: the question before a Quick Save says how
 * often it can be loaded (the owner's sentence, 12-24; no native speaker has read the translations), the one on the title's Resume page keeps only its own
 * last sentence. Known by the CRC of the game's text; columns: Japanese, English (Spanish with its language pack), French, Chinese (simplified,
 * traditional), Korean */
static const char *limit_text(const uint8_t *s, size_t n, int lang) {
    static const uint32_t ask[NLANG] = {0xd6ccdfc2, 0x4e35944f, 0x37898831, 0x88777165, 0x6cc58a20, 0x1d7fc606}, go[NLANG] = {0x21f4ad38, 0x977e7328, 0x14a6969c, 0x979feda8, 0xdfc5067c, 0x63408f84},
                                 head[NLANG] = {0x8f3df754, 0x2be7ba41, 0xe83cf87e, 0xec71dc53, 0x74966317, 0xf9af3eb1};
    static const char *const name[NLANG + 1] = {"再開", "Resume", "Continuer", "继续", "繼續", "이어하기", "Reanudar"};  /* the game's own word on the title */
    static const char *const times[NLANG + 1] = {"この中断データは%d回まで再開できます。", "You can load this Quick Save %d times.", "Vous pouvez charger cette \nsauvegarde rapide %d fois. \nVoulez-vous continuer ?",
                                                 "这个中断存档可以继续%d次。", "這個中斷存檔可以繼續%d次。", "이 중단 데이터로 %d번 이어할 수 있습니다.", "Puedes cargar este guardado rápido %d veces."};
    static const char *const any[NLANG + 1] = {"この中断データは何回でも再開できます。", "You can load this Quick Save as often as you like.",
                                               "Vous pouvez charger cette \nsauvegarde rapide autant de fois \nque vous voulez. \nVoulez-vous continuer ?", "这个中断存档可以无限次继续。", "這個中斷存檔可以無限次繼續。",
                                               "이 중단 데이터로 몇 번이든 이어할 수 있습니다.", "Puedes cargar este guardado rápido sin límite."};
    static const char *const resume[NLANG + 1] = {"再開しますか？", "Resume game?", "Voulez-vous continuer ?", "确认要继续吗？", "確認要繼續嗎？", "이어서 플레이하시겠습니까?", "¿Reanudar la partida?"};
    static char o[NLANG][200];
    if (!sl_on() || n < 12 || n > 400) return NULL;
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; i++) { c ^= s[i]; for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1; }
    c = ~c;
    const int l = lang == 1 && langpack_active() ? NLANG : lang, max = sl_quick_max();
    if (c == go[lang]) return resume[l];
    if (c == head[lang]) return name[l];
    if (c != ask[lang]) return NULL;
    if (max < 0) return any[l];
    if (max == 1 && l == 1) return "You can load this Quick Save 1 time.";
    if (max == 1 && l == NLANG) return "Puedes cargar este guardado rápido 1 vez.";
    snprintf(o[lang], sizeof o[lang], times[l], max);
    return o[lang];
}
static const str_t *other(const uint8_t *s, size_t n, int lang) {  /* the text that stands there in this run, NULL = as it is */
    for (int j = 0; j < NJOB; j++)
        if (g_now[j] != j && g_text[j][lang].n == n && !memcmp(g_text[j][lang].s, s, n)) return &g_text[g_now[j]][lang];
    return NULL;
}
static uint8_t *swap_texts(const uint8_t *t, size_t limit, int per, int nlang, size_t *out_len) {
    const int jobs = g_on && per == 2, lim = sl_on() && per == 1;  /* (the message tables have two strings for each language, the menu's texts one) */
    if ((!jobs && !lim) || nlang != NLANG || limit < 2) return NULL;
    const long strings = (long)(t[0] << 8 | t[1]) * per * nlang;
    size_t r = 2, w = 2;
    int hits = 0;
    uint8_t *o = NULL;
    for (int pass = 0; pass < 2; pass++) {  /* measure, then write */
        if (pass) {
            if (!hits || !(o = malloc(w + 16))) return NULL;
            memcpy(o, t, 2);
        }
        r = w = 2;
        for (long i = 0; i < strings; i++) {
            if (r + 3 > limit) { free(o); return NULL; }
            const size_t n = (size_t)t[r] << 8 | t[r + 1];
            if (n > limit - r - 3) { free(o); return NULL; }
            const char *own = lim ? limit_text(t + r + 2, n, (int)(i % NLANG)) : NULL;
            const str_t mine = {(uint8_t *)(uintptr_t)own, own ? (uint16_t)strlen(own) : 0};
            const str_t *x = own ? &mine : !jobs || i % 2 ? NULL : other(t + r + 2, n, (int)(i / 2 % NLANG));
            if (pass && x) { o[w] = (uint8_t)(x->n >> 8); o[w + 1] = (uint8_t)x->n; memcpy(o + w + 2, x->s, x->n); o[w + 2 + x->n] = 0; }
            else if (pass) memcpy(o + w, t + r, n + 3);
            else hits += x != NULL;
            w += (x ? x->n : n) + 3;
            r += n + 3;
        }
    }
    *out_len = w;
    rt_log("jobtext: %d texts changed (%s)\n", hits, lim ? "limited saving" : "job gifts");
    return o;
}
/* Place names the game left empty (owner 12-25, "Fix those too"). The Challenge Dungeon has its names only in Japanese and French, and "Challenge
 * B1F / B2F / B3F" in English; the other columns are empty strings. Four maps show the plain name on entering (2:1400, 2:1401, 3:1600, 6:2000),
 * two more the B1F / B2F ones: the game then draws its place-name bar with nothing in it. Our words stand in where, and only where, the game's own
 * string is empty; a language pack that fills one wins (it has run before). An entry is known by the CRC of its Japanese name, not by its number.
 * NOTE: the Chinese and Korean words are OURS. The game has no wording at all for this place in these languages (not in its messages either), so
 * a native speaker is welcome to correct them. Spanish follows the pack's "Desafio S1" for "Challenge B1F". */
static uint8_t *place_names(const uint8_t *t, size_t limit, int per, int nlang, size_t *out_len) {
    static const struct { uint32_t ja; const char *own[NLANG + 1]; } k[] = {  /* ja, en, fr, zh-Hans, zh-Hant, ko, es (in the English column with the pack on) */
        {0x6ffecae1, {NULL, "Challenge Dungeon", NULL, "挑战迷宫", "挑戰迷宮", "챌린지 던전", "Desafío"}},
        {0x9e131727, {NULL, NULL, NULL, "挑战迷宫 Ｂ１", "挑戰迷宮 Ｂ１", "챌린지 던전  B1F", NULL}},  /* (the game's own style: "雷鸣洞窟 Ｂ５", "뇌명의 동굴  B5F") */
        {0x8ca6b8c9, {NULL, NULL, NULL, "挑战迷宫 Ｂ２", "挑戰迷宮 Ｂ２", "챌린지 던전  B2F", NULL}},
        {0x341adfac, {NULL, NULL, NULL, "挑战迷宫 Ｂ３", "挑戰迷宮 Ｂ３", "챌린지 던전  B3F", NULL}},
    };
    if (per != 1 || nlang != NLANG || limit < 2) return NULL;
    const int count = t[0] << 8 | t[1];
    size_t r = 2, w = 2;
    int hits = 0;
    uint8_t *o = NULL;
    for (int pass = 0; pass < 2; pass++) {  /* measure, then write */
        if (pass) {
            if (!hits || !(o = malloc(w + 16))) return NULL;
            memcpy(o, t, 2);
        }
        r = w = 2;
        for (int e = 0; e < count; e++) {
            int which = -1;
            for (int l = 0; l < NLANG; l++) {
                if (r + 3 > limit) { free(o); return NULL; }
                const size_t n = (size_t)t[r] << 8 | t[r + 1];
                if (n > limit - r - 3) { free(o); return NULL; }
                if (!l && n >= 30 && n <= 42) {  /* (the four names are 30 or 42 bytes long) */
                    uint32_t c = 0xffffffffu;
                    for (size_t i = 0; i < n; i++) { c ^= t[r + 2 + i]; for (int b = 0; b < 8; b++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1; }
                    for (int q = 0; q < (int)(sizeof k / sizeof k[0]); q++) if (k[q].ja == ~c) which = q;
                }
                const char *own = which >= 0 && !n ? k[which].own[l == 1 && langpack_active() ? NLANG : l] : NULL;
                const size_t m = own ? strlen(own) : n;
                if (pass && own) { o[w] = (uint8_t)(m >> 8); o[w + 1] = (uint8_t)m; memcpy(o + w + 2, own, m); o[w + 2 + m] = 0; }
                else if (pass) memcpy(o + w, t + r, n + 3);
                else hits += own != NULL;
                w += m + 3;
                r += n + 3;
            }
        }
    }
    *out_len = w;
    rt_log("jobtext: %d empty place names filled (the Challenge Dungeon)\n", hits);
    return o;
}
int text_patch_on(void) { return 1; }  /* (the place names: always) */
uint8_t *text_patch(const uint8_t *t, size_t limit, int per, int nlang, int lang, size_t *out_len) {
    size_t n = 0, m = 0;
    uint8_t *a = swap_texts(t, limit, per, nlang, &n), *b = langpack_patch(a ? a : t, a ? n : limit, per, nlang, lang, out_len);
    if (b) { free(a); a = b; n = *out_len; }
    uint8_t *c = place_names(a ? a : t, a ? n : limit, per, nlang, &m);
    if (c) { free(a); *out_len = m; return c; }
    if (a) *out_len = n;
    return a;
}
