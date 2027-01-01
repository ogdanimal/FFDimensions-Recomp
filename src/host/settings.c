/* Host settings file, see settings.h. Plain "key=value" lines; '#' comments; unknown keys are ignored. */
#include "../runtime/pixpack.h"
#include "../runtime/font.h"
#include "../runtime/bgmresume.h"
#include "settings.h"
#include "ratelist.h"
#include "update_ver.h"
#include "remap.h"
#include "../runtime/runtime.h"
#include "../runtime/testhooks.h"
#include "../gfx/gl1.h"
#include "../runtime/interp_core.h"
#include "../runtime/rewards.h"
#include "../runtime/lootrate.h"
#include "../runtime/rewardrate.h"
#include "../runtime/gamerules.h"
#include "../runtime/minimap.h"
#include "../runtime/talkbox.h"
#include "../runtime/talktype.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>  /* _commit */
#include "../runtime/win32.h"  /* win32_replace */
#else
#include <unistd.h>  /* fsync */
#endif
#ifdef _WIN32
#include <direct.h>
#endif

/* designated: a field added to settings_t in the middle can no longer shift the later defaults (12-11: the scaling field did) */
settings_t g_settings = {.custom_assets = 1, .language = -1, .window_mode = WM_WINDOWED, .width = 1280, .height = 720, .vsync = 1, .volume = 100,
                         .pause_unfocused = 1, .music_resume = 1, .message_text = 0, .dialog_portraits = 1, .talk_height = 1, .menu_sounds = 1, .run_code = 1, .menu_portraits = 1, .filter = 0, .supersample = 1, .post = 0, .widescreen = WS_FIT, .scaling = SC_FIT,
                         .ff_speed = 2, .controller_ui = 0, .button_glyphs = BG_AUTO, .window_color = WINDOW_COLOR_DEFAULT, .upscale = UP_OFF,
                         .bestiary_show = 1, .bestiary_notice = 1, .motion_smoothing = 0, .exp_rate = 100, .gil_rate = 100, .jp_rate = 100, .drop_rate = 100, .steal_rate = 100, .job_free = 3, .encounter_rate = 100, .encounter_back = 100, .invincible = 0, .battle_speed = 100, .difficulty = 1, .level_cap = 99, .always_run = 0, .field_zoom = FZ_OFF, .turn_marker = 2, .mini_map_place = MM_STANDARD, .mini_map_size = 100, .mini_map_area = MM_AREA_16_9, .ff_mode = 0, .touch_controls = 1, .touch_size = 100, .low_latency = LOW_LATENCY_DEFAULT, .frame_rate = 60};  /* motion_smoothing / controller_ui: on / auto from settings_load (owner 12-11), off without a settings file (tests) */

int g_mm_place = MM_STANDARD, g_mm_size = 100, g_mm_area = MM_AREA_16_9, g_mm_pad, g_mm_prompt, g_mm_ncover;  /* runtime/minimap.h */
float g_mm_cover[MM_COVERS][4];
static const char *const k_mmplace_tags[MM_PLACES] = {"standard", "top_left", "top_right", "bottom_left", "bottom_right"}, *const k_mmarea_tags[MM_AREAS] = {"4:3", "16:9", "full"};
int g_menu_faces = 1;  /* settings.ini menu_portraits (runtime/portraits.h: PT_SPRITES, PT_PIXEL, PT_HD) */
const int k_lang_codes[LANG_COUNT] = {0, 1, 2, LANG_ES, 6, 7, 8};

static int ci_cmp(const char *a, const char *b);
/* x * 100 rounded as an int; a huge, inf or nan value from a hand-edited file is clamped / 0 (no out-of-range cast: UBSan, fuzz-settings) */
static int pct_of(double x) { return x != x ? 0 : x > 1e6 ? 1000000 : x < -1e6 ? -1000000 : (int)(x * 100.0 + 0.5); }
/* battle_speed: "1.5x" -> percent, 50..400 in steps of 50 */
static int parse_rate(const char *v) {
    char *end;
    double x = strtod(v, &end);
    int pct = pct_of(x);
    if (!ci_cmp(v, "off") || (end != v && x == 0.0 && (!*end || !ci_cmp(end, "x")))) return 0;
    if (x <= 0.0) return 100;
    pct = (pct + 25) / 50 * 50;
    return pct < 50 ? 50 : pct > 400 ? 400 : pct;
}
static int parse_rate_any(const char *v) {  /* encounter_rate: 0.5x .. 4x by 0.5x (owner 12-19; the old 0.25x reads as 0.5x) */
    double x = atof(v);
    int pct = pct_of(x);
    if (pct == 25) return 50;
    return pct >= 50 && pct <= 400 && pct % 50 == 0 ? pct : 100;
}
void settings_rate_text(int pct, char *out, int n) {
    if (pct == 0) { snprintf(out, (size_t)n, "Off"); return; }
    if (pct == 25) { snprintf(out, (size_t)n, "0.25x"); return; }
    if (pct % 50) snprintf(out, (size_t)n, "%d.%02dx", pct / 100, pct % 100);  /* 1.25x (the drop and steal rates) */
    else if (pct % 100) snprintf(out, (size_t)n, "%d.%dx", pct / 100, pct % 100 / 10);
    else snprintf(out, (size_t)n, "%dx", pct / 100);
}
const char *const k_lang_names[LANG_COUNT] = {"\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e", "English", "Fran\xc3\xa7" "ais", "Espa\xc3\xb1ol",
                                              "\xe7\xae\x80\xe4\xbd\x93\xe4\xb8\xad\xe6\x96\x87",
                                              "\xe7\xb9\x81\xe9\xab\x94\xe4\xb8\xad\xe6\x96\x87",
                                              "\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4"};
const char *const k_lang_tags[LANG_COUNT] = {"ja", "en", "fr", "es", "zh-Hans", "zh-Hant", "ko"};
static const char *const k_mode_tags[WM_COUNT] = {"windowed", "borderless", "exclusive"};
const char *const k_filter_tags[3] = {"original", "sharp", "nearest"};
const char *const k_post_tags[3] = {"off", "crt", "sharp"};
const char *const k_ws_tags[WS_COUNT] = {"off", "16:9", "21:9", "fit"};
const char *const k_pxpreset_tags[3] = {"full", "characters", "custom"};
const char *const k_pxcat_tags[PXC_COUNT] = {"", "tiles", "fieldchr", "battlechr", "monsters", "battlebg", "effects", "cards", "portraits", "icons", "digits"};
const char *const k_scaling_tags[SC_COUNT] = {"fit", "pixel"};
static const char *frame_rate_tag(int hz) { static char b[16]; if (!hz) return "display"; snprintf(b, sizeof b, "%d", hz); return b; }
const char *const k_fzoom_tags[FZ_COUNT] = {"off", "1.25", "1.5"};
const float k_fzoom_factor[FZ_COUNT] = {1.0f, 1.25f, 1.5f};
const char *const k_upscale_tags[UP_COUNT] = {"off", "scale2x", "scale3x", "xbr4x", "xbrz3x", "xbrz4x"};
const char *const k_cui_tags[3] = {"off", "auto", "on"};
static const char *const k_jstory_tags[] = {"standard", "none", "half", "2x", "3x", "4x", "6x", "8x", "12x", "16x", "shuffled", "random"};  /* JP_STORY_* (jobpoints.h) */
const char *const k_onoff_tags[2] = {"off", "on"};
static const char *const k_faces_tags[3] = {"sprites", "pixel", "hd"};
const char *const k_difficulty_tags[3] = {"easy", "normal", "hard"};
const char *const k_glyph_tags[BG_COUNT] = {"auto", "xbox", "playstation", "nintendo", "keyboard"};

/* case-insensitive ASCII compare (no SDL here: the headless host links this file too) */
static int ci_cmp(const char *a, const char *b) {
    for (;; a++, b++) {
        int x = *a >= 'A' && *a <= 'Z' ? *a + 32 : *a, y = *b >= 'A' && *b <= 'Z' ? *b + 32 : *b;
        if (x != y || !x) return x - y;
    }
}

static const char *const k_mtext_tags[TT_SPEEDS] = {"instant", "slow", "normal", "fast"};
static const char *const k_mstyle_tags[] = {"original", "imode-thin", "imode-thick"};
static const char *const k_bwidth_tags[] = {"compact", "full"}, *const k_bpos_tags[] = {"standard", "lower"}, *const k_bsize_tags[] = {"standard", "large"};
talk_set_t g_talk = {0, TALK_FACE_SMALL, 0, TALK_MIDDLE};  /* the message window of talks (runtime/talkbox.h), dialog_portraits with it (runtime/dlgfaces.h) */
static const char *const k_tname_tags[] = {"box", "inside"}, *const k_tplace_tags[] = {"inside", "outside"}, *const k_tface_tags[TALK_FACES] = {"off", "small", "medium", "large"}, *const k_theight_tags[TALK_HEIGHTS] = {"low", "middle", "high"};
int g_msg_typed;  /* settings.ini message_text: the text of talks letter by letter (runtime/talktype.h TT_*) */
int g_dlg_full, g_dlg_lower, g_dlg_large;  /* owner 12-18: the dialog (field message) window settings, the same three (enhance.c / enhance113.c) */
int g_bui_full, g_bui_lower, g_bui_large;  /* the battle window settings for the engines (enhance.c / enhance113.c, wsaxis.h) */
static int tag_index(const char *v, const char *const *tags, int n, int def) {
    for (int i = 0; i < n; i++)
        if (!ci_cmp(v, tags[i])) return i;
    rt_log("settings: unknown value \"%s\" (allowed: %s ...), default \"%s\" used\n", v, tags[0], tags[def]);  /* e.g. widescreen=32:9: use fit */
    return def;
}

static char g_path[1200];
int g_settings_migrated;  /* settings_load moved an old file's widescreen=off to fit (the window hosts write the file once) */
#define SETTINGS_VERSION 3   /* 2 (12-10): widescreen default fit; files without it (or below) that say off are moved to fit once.
                                * 3 (12-14): turn_marker default auto; files below 3 that say side (the old default) are moved to auto once
                                * also bump config.new.settings_version in recomplauncher.json */



int settings_lang_index(int code) {
    for (int i = 0; i < LANG_COUNT; i++)
        if (k_lang_codes[i] == code) return i;
    return -1;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static int s_ws_off(void) { return g_settings.widescreen == WS_OFF; }

/* tests: FFD_WIDESCREEN=off|16:9|21:9|fit wins over the file and the default (refdiff, dev.py and scene.sh pin "off": the gates compare
 * with the original picture, 12-10 default = fit) */
static void settings_env_overrides(void) {
    const char *e = getenv("FFD_WIDESCREEN");
    if (e && *e) { g_settings.widescreen = tag_index(e, k_ws_tags, WS_COUNT, WS_FIT); rt_log("settings: FFD_WIDESCREEN=%s\n", e); }
    /* FFD_CONTROLLER_UI=off|auto|on (12-11, after item B's auto default): refdiff pins "off", since its key routes would flip the recomp app to the
     * controller look while the ref app (original game) keeps the touch look */
    e = getenv("FFD_SCALING");  /* fit | pixel */
    if (e && *e) { g_settings.scaling = tag_index(e, k_scaling_tags, SC_COUNT, SC_FIT); rt_log("settings: FFD_SCALING=%s\n", e); }
    e = getenv("FFD_FIELD_ZOOM");  /* off | 1.25 | 1.5 */
    if (e && *e) { g_settings.field_zoom = tag_index(e, k_fzoom_tags, FZ_COUNT, FZ_OFF); rt_log("settings: FFD_FIELD_ZOOM=%s\n", e); }
    e = getenv("FFD_CONTROLLER_UI");
    if (e && *e) { g_settings.controller_ui = tag_index(e, k_cui_tags, 3, 0); rt_log("settings: FFD_CONTROLLER_UI=%s\n", e); }
    e = getenv("FFD_LEVEL_CAP");  /* 99 | 150 | 255 (level cap tests) */
    if (e && *e) { int p = atoi(e); g_settings.level_cap = p == 150 || p == 255 ? p : 99; rt_log("settings: FFD_LEVEL_CAP=%s\n", e); }
}

/* the art set category c shows (artsets.h artsets_env; no SDL here, the headless hosts link this file): the one chosen, else the default. A chosen
 * set that is not installed counts as not chosen */
static const char *art_set_or(const char *id) {
    const char *def = getenv("FFD_SETS_DEFAULT"), *l = getenv("FFD_SETS");
    char k[40];
    if (!strcmp(id, PXSET_IMODE)) return id;
    snprintf(k, sizeof k, ",%.24s,", id);
    if (*id && l && strstr(l, k)) return id;
    return def && *def ? def : PXSET_FIRST;
}
const char *settings_art_set(const settings_t *s, int c) { return art_set_or(s->pix_src[c] == PXS_SET ? s->pix_set[c] : ""); }
static int src_parse(const char *v, char *set, size_t n);
const char *settings_own_base(const settings_t *s, int c, int *src) {
    static char set[24];
    *src = src_parse(s->pix_before[c], set, sizeof set);
    const char *id = art_set_or(*src == PXS_SET ? set : "");
    return strcmp(id, PXSET_OWN) ? id : PXSET_FIRST;  /* (nothing but the own set there: then the conversion) */
}
/* ORCH 12-20 / M's recheck 2: the Preset the Art source rows make: Full (all Pixel art), Characters only (the characters Pixel art, the rest
 * HD Redrawn art), else Custom. Picking Full / Characters only sets the rows; a row changed by hand (or a file) gives the preset back */
/* A kind the player's art has no pictures of has no row in Customize and shows 1.2.0's art whatever is set: it says nothing about the look (B's review
 * 12-24: with one such kind left on HD, Art pack said "Custom" though every row agreed). The menu tells which kinds have pictures; without it: all */
static int (*g_pix_kind_has)(int c);
void settings_pix_kinds(int (*has)(int c)) { g_pix_kind_has = has; }
int settings_pix_kind(int c) { return !g_pix_kind_has || g_pix_kind_has(c); }
int settings_pix_preset_of(const settings_t *s) {
    int full = 1, chars = 1;
    const char *first = NULL;  /* Full: the same art set for every kind (one set: always) */
    for (int c = 1; c < PXC_COUNT; c++) {
        if (!settings_pix_kind(c)) continue;
        if (!first) first = settings_art_set(s, c);
        if (strcmp(settings_art_set(s, c), first)) full = 0;
        const int is_char = c == PXC_FIELDCHR || c == PXC_BATTLECHR || c == PXC_PORTRAIT;
        if (s->pix_src[c] == PXS_ORIG) full = 0;
        if ((s->pix_src[c] == PXS_ORIG) == is_char) chars = 0;
    }
    return full ? 0 : chars ? 1 : 2;
}

/* pixel_source_<category>: original, set:<id> (an art set, "mixed" or "imode"), anything else (pixel, and auto / imode / yours of older files):
 * Pixel art. Versions before v0.8.0 read set:<id> as Pixel art */
static int src_parse(const char *v, char *set, size_t sn) {
    set[0] = 0;
    if (strncmp(v, "set:", 4)) return !ci_cmp(v, "original") ? PXS_ORIG : PXS_AUTO;
    size_t n = strspn(v + 4, "abcdefghijklmnopqrstuvwxyz0123456789-");
    if (!n || v[4 + n] || n >= sn) return PXS_AUTO;
    memcpy(set, v + 4, n + 1);
    return PXS_SET;
}
static void pix_src_read(settings_t *s, int c, const char *v) { s->pix_src[c] = src_parse(v, s->pix_set[c], sizeof s->pix_set[c]); }
static void src_word(const settings_t *s, int c, char *out, size_t n) {  /* as the file has it */
    snprintf(out, n, "%s%s", s->pix_src[c] == PXS_ORIG ? "original" : s->pix_src[c] == PXS_SET ? "set:" : "pixel", s->pix_src[c] == PXS_SET ? s->pix_set[c] : "");
}
static int is_own(const settings_t *s, int c) { return s->pix_src[c] == PXS_SET && !strcmp(s->pix_set[c], PXSET_OWN); }
#define CHR_BITS (1u << PXC_FIELDCHR | 1u << PXC_BATTLECHR | 1u << PXC_PORTRAIT)
static unsigned chr_bits(unsigned k) { return k & CHR_BITS ? k | CHR_BITS : k; }  /* one Characters choice (settings_pix_characters) */
int settings_own_import(settings_t *s, unsigned fresh, unsigned moved) {
    int n = 0;
    fresh = chr_bits(fresh); moved = chr_bits(moved);
    for (int c = 1; c < PXC_COUNT; c++) {
        const int first = s->pix_src[c] == PXS_SET && !strcmp(s->pix_set[c], PXSET_FIRST);  /* (that was where they were) */
        if (is_own(s, c) || !(fresh >> c & 1 || (moved >> c & 1 && (s->pix_src[c] == PXS_AUTO || first)))) continue;
        if (moved >> c & 1 && first) snprintf(s->pix_before[c], sizeof s->pix_before[c], "pixel"); else src_word(s, c, s->pix_before[c], sizeof s->pix_before[c]);
        s->pix_src[c] = PXS_SET;
        snprintf(s->pix_set[c], sizeof s->pix_set[c], "%s", PXSET_OWN);
        n++;
    }
    if (n) s->pix_preset = settings_pix_preset_of(s);
    return n != 0;
}
int settings_own_gone(settings_t *s) {
    int n = 0;
    for (int c = 1; c < PXC_COUNT; c++) {
        if (is_own(s, c)) { pix_src_read(s, c, s->pix_before[c]); if (is_own(s, c)) { s->pix_src[c] = PXS_AUTO; s->pix_set[c][0] = 0; } n++; }
        s->pix_before[c][0] = 0;
    }
    if (n) s->pix_preset = settings_pix_preset_of(s);
    return n != 0;
}
void settings_pix_characters(settings_t *s) {  /* owner 12-20 (issue #18): one Characters choice for the field, the battle and the menus */
    s->pix_src[PXC_BATTLECHR] = s->pix_src[PXC_PORTRAIT] = s->pix_src[PXC_FIELDCHR];
    memcpy(s->pix_set[PXC_BATTLECHR], s->pix_set[PXC_FIELDCHR], sizeof s->pix_set[0]);
    memcpy(s->pix_set[PXC_PORTRAIT], s->pix_set[PXC_FIELDCHR], sizeof s->pix_set[0]);
}

void settings_load(const char *path) {
    snprintf(g_path, sizeof g_path, "%s", path);
    /* owner 12-11 (item B): controller_ui defaults to auto (touch look until a pad / key press) for a fresh install or a file without the key;
     * a saved value stays (every older build wrote the key, so existing files keep their off). The struct default stays off: headless runs
     * without FFD_SETTINGS (the test tools) never get here and keep the original look. */
    g_settings.controller_ui = CTRLUI_AUTO;
    /* owner 12-11: motion_smoothing defaults to on the same way (fresh install or a file without the key; a saved off stays). The struct
     * default stays off for the headless test tools; the tools that pass a settings file pin FFD_MOTION_SMOOTH=0 (or write the key). */
    g_settings.motion_smoothing = 1;
    remap_defaults();
    remap_news = 0;
    remap_deadzone_pct = 25;
    FILE *f = fopen(path, "r");
    if (!f) { rt_log("settings: %s not found, defaults\n", path); settings_env_overrides(); return; }
    char line[256];
    int ver = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n#;")] = 0;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char *k = line, *v = eq + 1;
        while (*k == ' ' || *k == '\t') k++;
        for (char *e = k + strlen(k); e > k && (e[-1] == ' ' || e[-1] == '\t');) *--e = 0;
        while (*v == ' ' || *v == '\t') v++;
        for (char *e = v + strlen(v); e > v && (e[-1] == ' ' || e[-1] == '\t');) *--e = 0;
        settings_t *s = &g_settings;
        if (!strcmp(k, "settings_version")) ver = atoi(v);
        else if (remap_parse(k, v)) {}  /* pad_* / key_* / stick_deadzone (remap.c, owner 12-12) */
        else if (!strcmp(k, "language")) {
            s->language = -1;
            for (int i = 0; i < LANG_COUNT; i++)
                if (!ci_cmp(v, k_lang_tags[i])) s->language = k_lang_codes[i];
        } else if (!strcmp(k, "window_mode")) {
            for (int i = 0; i < WM_COUNT; i++)
                if (!ci_cmp(v, k_mode_tags[i])) s->window_mode = i;
#ifdef __APPLE__
            if (s->window_mode == WM_EXCLUSIVE) s->window_mode = WM_BORDERLESS;  /* no exclusive mode on macOS, settings_ui.c */
#endif
        } else if (!strcmp(k, "window_width")) s->width = clampi(atoi(v), 320, 16384);
        else if (!strcmp(k, "window_height")) s->height = clampi(atoi(v), 180, 16384);
        else if (!strcmp(k, "vsync")) s->vsync = atoi(v) != 0;
        else if (!strcmp(k, "volume")) s->volume = clampi(atoi(v), 0, 100);
        else if (!strcmp(k, "pause_unfocused")) s->pause_unfocused = atoi(v) != 0;
        else if (!strcmp(k, "filter")) s->filter = tag_index(v, k_filter_tags, 3, 0);
        else if (!strcmp(k, "supersample")) s->supersample = atoi(v) >= 2 || !ci_cmp(v, "2x") ? 2 : 1;
        else if (!strcmp(k, "post")) s->post = tag_index(v, k_post_tags, 3, 0);
        else if (!strcmp(k, "widescreen")) s->widescreen = tag_index(v, k_ws_tags, WS_COUNT, WS_FIT);
        else if (!strcmp(k, "scaling")) s->scaling = tag_index(v, k_scaling_tags, SC_COUNT, SC_FIT);
        else if (!strcmp(k, "fast_forward_speed")) s->ff_speed = clampi(atoi(v), 2, 4);
        else if (!strcmp(k, "motion_smoothing")) s->motion_smoothing = tag_index(v, k_onoff_tags, 2, 0);
        else if (!strcmp(k, "controller_ui")) s->controller_ui = tag_index(v, k_cui_tags, 3, 0);
        else if (!strcmp(k, "button_glyphs")) s->button_glyphs = tag_index(v, k_glyph_tags, BG_COUNT, BG_AUTO);
        else if (!strcmp(k, "window_color")) {
            int r, g, b;
            if (sscanf(v, "%d,%d,%d", &r, &g, &b) == 3) s->window_color = clampi(r, 0, 31) << 10 | clampi(g, 0, 31) << 5 | clampi(b, 0, 31);
        }
        else if (!strcmp(k, "upscale")) s->upscale = tag_index(v, k_upscale_tags, UP_COUNT, UP_OFF);
        else if (!strcmp(k, "exp_rate")) s->exp_rate = reward_parse(v);
        else if (!strcmp(k, "gil_rate")) s->gil_rate = reward_parse(v);
        else if (!strcmp(k, "ap_rate") || !strcmp(k, "jp_rate")) s->jp_rate = reward_parse(v);  /* BACKLOG #8: jp_rate = the old name (v0.1.1) */
        else if (!strcmp(k, "drop_rate")) s->drop_rate = loot_parse(v);
        else if (!strcmp(k, "steal_rate")) s->steal_rate = loot_parse(v);
        else if (!strcmp(k, "battle_speed")) { int p = parse_rate(v); s->battle_speed = p >= 100 && p <= 400 && p % 50 == 0 ? p : 100; }
        else if (!strcmp(k, "invincible")) s->invincible = tag_index(v, k_onoff_tags, 2, 0);
        else if (!strcmp(k, "music_resume")) s->music_resume = tag_index(v, k_onoff_tags, 2, 1);
        else if (!strcmp(k, "menu_portraits")) s->menu_portraits = !ci_cmp(v, "off") ? 0 : !ci_cmp(v, "on") ? 1 : tag_index(v, k_faces_tags, 3, 1);  /* (off, on: up to 0.9.7) */
        else if (!strcmp(k, "bestiary_view")) s->bestiary_view = !ci_cmp(v, "big");
        else if (!strcmp(k, "bestiary_show")) s->bestiary_show = !ci_cmp(v, "defeated") ? 0 : !ci_cmp(v, "story") ? 2 : !ci_cmp(v, "all") ? 3 : 1;
        else if (!strcmp(k, "update_look")) s->update_look = !ci_cmp(v, "yes") ? 1 : !ci_cmp(v, "no") ? 2 : 0;
        else if (!strcmp(k, "update_last")) s->update_last = clampi(atoi(v), 0, 1000000);
        else if (!strcmp(k, "update_skip")) snprintf(s->update_skip, sizeof s->update_skip, "%s", update_ver_ok(v) ? v : "");
        else if (!strcmp(k, "update_failed")) snprintf(s->update_failed, sizeof s->update_failed, "%s", update_ver_ok(v) ? v : "");
        else if (!strcmp(k, "bestiary_notice")) s->bestiary_notice = ci_cmp(v, "off") != 0;
        else if (!strcmp(k, "mini_map_place")) s->mini_map_place = tag_index(v, k_mmplace_tags, MM_PLACES, MM_STANDARD);
        else if (!strcmp(k, "mini_map_area")) s->mini_map_area = tag_index(v, k_mmarea_tags, MM_AREAS, MM_AREA_16_9);
        else if (!strcmp(k, "mini_map_size")) { const int p = atoi(v); s->mini_map_size = p == 75 || p == 125 || p == 150 ? p : 100; }
        else if (!strcmp(k, "run_code")) s->run_code = tag_index(v, k_onoff_tags, 2, 1);
        else if (!strcmp(k, "menu_sounds")) s->menu_sounds = tag_index(v, k_onoff_tags, 2, 1);
        else if (!strcmp(k, "battle_windows")) s->battle_full = tag_index(v, k_bwidth_tags, 2, 0);
        else if (!strcmp(k, "battle_position")) s->battle_lower = tag_index(v, k_bpos_tags, 2, 0);
        else if (!strcmp(k, "battle_size")) s->battle_large = tag_index(v, k_bsize_tags, 2, 0);
        else if (!strcmp(k, "dialog_windows")) s->dialog_full = tag_index(v, k_bwidth_tags, 2, 0);
        else if (!strcmp(k, "dialog_position")) s->dialog_lower = tag_index(v, k_bpos_tags, 2, 0);
        else if (!strcmp(k, "dialog_size")) s->dialog_large = tag_index(v, k_bsize_tags, 2, 0);
        else if (!strcmp(k, "dialog_portraits")) s->dialog_portraits = !ci_cmp(v, "on") ? TALK_FACE_SMALL : tag_index(v, k_tface_tags, TALK_FACES, TALK_FACE_SMALL);  /* ("on": until 0.9.7) */
        else if (!strcmp(k, "talk_name")) s->talk_inside = tag_index(v, k_tname_tags, 2, 0);
        else if (!strcmp(k, "talk_portrait_place")) s->talk_outside = tag_index(v, k_tplace_tags, 2, 0);
        else if (!strcmp(k, "talk_height")) s->talk_height = tag_index(v, k_theight_tags, TALK_HEIGHTS, TALK_MIDDLE);
        else if (!strcmp(k, "message_text")) s->message_text = tag_index(v, k_mtext_tags, TT_SPEEDS, TT_INSTANT);
        else if (!strcmp(k, "custom_assets")) {}  /* owner 12-20: no Custom assets switch: the player's art and the i-mode art are one Pixel art set (an old "off" is ignored) */
        else if (!strcmp(k, "font")) s->font_custom = !ci_cmp(v, "custom");
        else if (!strcmp(k, "menu_style")) s->menu_style = tag_index(v, k_mstyle_tags, 3, 0);
        /* pixel_map_rule (complete / always): owner 12-20, the row is gone; 95 % covered is fixed, an old value is ignored and not written */
        else if (!strcmp(k, "pixel_missing_art")) s->pix_missing = !ci_cmp(v, "half");
        else if (!strcmp(k, "pixel_grid")) s->pix_smooth = !ci_cmp(v, "smooth");
        else if (!strcmp(k, "pixel_field_zoom")) s->pix_zoom = !ci_cmp(v, "allowed") ? -1 : tag_index(v, k_fzoom_tags, FZ_COUNT, FZ_OFF);  /* (until v0.8.1: locked, or allowed = as field_zoom) */
        else if (!strcmp(k, "pixel_mode_pixel_perfect")) s->pix_perfect = !ci_cmp(v, "on");
        else if (!strcmp(k, "pixel_map_variants")) s->pix_novariants = !ci_cmp(v, "off");
        else if (!strcmp(k, "pixel_colours")) s->pix_c120 = !ci_cmp(v, "1.2.0");
        else if (!strcmp(k, "pixel_preset")) s->pix_preset = tag_index(v, k_pxpreset_tags, 3, 0);
        else if (!strcmp(k, "pixel_source_characters")) pix_src_read(s, PXC_FIELDCHR, v);  /* owner 12-20: one Characters row */
        else if (!strncmp(k, "pixel_before_", 13)) {  /* what the own set's gaps show */
            for (int c = 1; c < PXC_COUNT; c++)
                if (!strcmp(k + 13, c == PXC_FIELDCHR ? "characters" : k_pxcat_tags[c])) {
                    snprintf(s->pix_before[c], sizeof s->pix_before[c], "%s", v);
                    if (c == PXC_FIELDCHR) { memcpy(s->pix_before[PXC_BATTLECHR], s->pix_before[c], sizeof s->pix_before[c]); memcpy(s->pix_before[PXC_PORTRAIT], s->pix_before[c], sizeof s->pix_before[c]); }
                }
        }
        else if (!strncmp(k, "pixel_source_", 13)) { for (int c = 1; c < PXC_COUNT; c++) if (!strcmp(k + 13, k_pxcat_tags[c])) pix_src_read(s, c, v); }
        else if (!strcmp(k, "encounter_rate")) { s->encounter_rate = !ci_cmp(v, "off") ? 0 : parse_rate_any(v); if (s->encounter_rate) s->encounter_back = s->encounter_rate; }
        else if (!strcmp(k, "encounter_back")) { const int b = parse_rate_any(v); if (b > 0 && !s->encounter_rate) s->encounter_back = b; }
        else if (!strcmp(k, "difficulty")) s->difficulty = tag_index(v, k_difficulty_tags, 3, 1);
        else if (!strcmp(k, "level_cap")) { int p = atoi(v); s->level_cap = p == 150 || p == 255 ? p : 99; }
        else if (!strcmp(k, "enemies_follow")) s->enemies_follow = tag_index(v, k_onoff_tags, 2, 0);
        else if (!strcmp(k, "job_story")) s->job_story = tag_index(v, k_jstory_tags, 12, 0);
        else if (!strcmp(k, "job_story_draw")) s->job_story_seed = (unsigned)strtoul(v, NULL, 10);
        else if (!strcmp(k, "job_free_levels")) { char *e; const long n = strtol(v, &e, 10); s->job_free = e == v || n < 0 || n > 20 ? 3 : (int)n; }
        else if (!strcmp(k, "job_raise")) s->job_costs_nothing = !ci_cmp(v, "free");
        else if (!strcmp(k, "job_take_back")) s->job_take_all = !ci_cmp(v, "all");
        else if (!strcmp(k, "job_drop")) s->job_forget = !ci_cmp(v, "forget");
        else if (!strcmp(k, "save_anywhere")) s->save_anywhere = tag_index(v, k_onoff_tags, 2, 0);
        else if (!strcmp(k, "any_job")) s->any_job = tag_index(v, k_onoff_tags, 2, 0);
        else if (!strcmp(k, "always_run")) s->always_run = tag_index(v, k_onoff_tags, 2, 0);
        else if (!strcmp(k, "pixel_mode")) s->pixel_mode = tag_index(v, k_onoff_tags, 2, 0);
        else if (!strcmp(k, "field_zoom")) s->field_zoom = tag_index(v, k_fzoom_tags, FZ_COUNT, FZ_OFF);
        else if (!strcmp(k, "turn_marker")) s->turn_marker = !ci_cmp(v, "above") ? 1 : !ci_cmp(v, "side") ? 0 : 2;
        else if (!strcmp(k, "ff_mode")) s->ff_mode = !ci_cmp(v, "toggle");
        else if (!strcmp(k, "touch_controls")) s->touch_controls = tag_index(v, k_cui_tags, 3, 1);  /* off / auto / on */
        else if (!strcmp(k, "touch_movement")) s->touch_dpad = !ci_cmp(v, "dpad");
        else if (!strcmp(k, "touch_battle")) s->touch_battle = !ci_cmp(v, "all");
        else if (!strcmp(k, "touch_menus")) s->touch_menus = !ci_cmp(v, "all");
        else if (!strcmp(k, "touch_size")) { int p = atoi(v); s->touch_size = p == 70 || p == 85 || p == 115 || p == 130 || p == 150 ? p : 100; }
        else if (!strcmp(k, "low_latency")) s->low_latency = tag_index(v, k_onoff_tags, 2, LOW_LATENCY_DEFAULT);
        else if (!strcmp(k, "frame_rate")) s->frame_rate = !ci_cmp(v, "display") ? 0 : rate_valid(atoi(v)) && atoi(v) ? atoi(v) : 60;
    }
    fclose(f);
    /* owner 12-20 (issue #18): ONE Characters choice for the field, the battle, the menus and the save list (fieldchr, battlechr, portraits);
     * an older file with different values takes the field characters' */
    settings_pix_characters(&g_settings);
    if (g_settings.pix_zoom < 0) g_settings.pix_zoom = g_settings.field_zoom;  /* "allowed" */
    g_settings.pix_preset = settings_pix_preset_of(&g_settings);  /* ORCH 12-20: the Preset follows the rows (an older or hand-edited file) */
    {   /* 0.9.3.1: an older or hand-edited file may leave nothing that opens the settings (not written back by itself) */
        remap_loaded();
        int kept = remap_keep_menu();
        if (kept) rt_log("settings: %s: nothing opened the settings:%s%s again\n", path, kept & RM_KEPT_KEY ? " F1" : "", kept & RM_KEPT_PAD ? " Back" : "");
    }
    if (ver < 3 && g_settings.turn_marker == 0) {  /* owner 12-14: the old default side becomes auto (above the head in the controller look); a Side chosen later is kept */
        g_settings.turn_marker = 2;
        g_settings_migrated = 1;
        rt_log("settings: %s: settings_version %d < 3, turn_marker side -> auto (once)\n", path, ver);
    }
    if (ver < 2 && s_ws_off()) {  /* owner 12-10: older builds wrote off as their default; an Off chosen later is kept */
        g_settings.widescreen = WS_FIT;
        g_settings_migrated = 1;
        rt_log("settings: %s: settings_version %d < 2, widescreen off -> fit (once)\n", path, ver);
    }
    settings_env_overrides();
    rt_log("settings: %s: language %d, window %s %dx%d, vsync %d, volume %d, pause_unfocused %d, filter %s, supersample %d, "
           "post %s, widescreen %s, scaling %s, fast_forward_speed %d, motion_smoothing %s, controller_ui %s, button_glyphs %s, upscale %s, "
           "rates exp %d%% gil %d%% ap %d%%, encounter %d%%, battle_speed %d%%, invincible %s\n", path,
           g_settings.language, k_mode_tags[g_settings.window_mode], g_settings.width, g_settings.height, g_settings.vsync,
           g_settings.volume, g_settings.pause_unfocused, k_filter_tags[g_settings.filter], g_settings.supersample,
           k_post_tags[g_settings.post], k_ws_tags[g_settings.widescreen], k_scaling_tags[g_settings.scaling], g_settings.ff_speed,
           k_onoff_tags[g_settings.motion_smoothing], k_cui_tags[g_settings.controller_ui], k_glyph_tags[g_settings.button_glyphs], k_upscale_tags[g_settings.upscale],
           g_settings.exp_rate, g_settings.gil_rate, g_settings.jp_rate, g_settings.encounter_rate, g_settings.battle_speed,
           k_onoff_tags[g_settings.invincible]);  /* Fable 2.5 */
    rt_log("settings: level_cap %d\n", g_settings.level_cap);
    rt_log("settings: difficulty %s, always_run %s, field_zoom %s, low_latency %s, frame_rate %d\n", k_difficulty_tags[g_settings.difficulty],
           k_onoff_tags[g_settings.always_run], k_fzoom_tags[g_settings.field_zoom], k_onoff_tags[g_settings.low_latency], g_settings.frame_rate);  /* owner 12-12 */
}

void settings_set_path(const char *path) { snprintf(g_path, sizeof g_path, "%s", path); }  /* the data folder moved (12-11) */

/* what is in the file, as far as the menu knows: the values at the last mark (the menu opened, or the file was written). A plain copy to compare with */
static struct { settings_t s; int pad[RM_COUNT], pad2[RM_COUNT], key[RM_COUNT][2], dz; } g_mark;
void settings_mark(void) {
    memcpy(&g_mark.s, &g_settings, sizeof g_mark.s);
    memcpy(g_mark.pad, remap_pad, sizeof g_mark.pad); memcpy(g_mark.pad2, remap_pad2, sizeof g_mark.pad2); memcpy(g_mark.key, remap_key, sizeof g_mark.key);
    g_mark.dz = remap_deadzone_pct;
}
int settings_changed(void) {
    return memcmp(&g_mark.s, &g_settings, sizeof g_mark.s) || memcmp(g_mark.pad, remap_pad, sizeof g_mark.pad) || memcmp(g_mark.pad2, remap_pad2, sizeof g_mark.pad2) || memcmp(g_mark.key, remap_key, sizeof g_mark.key)
        || g_mark.dz != remap_deadzone_pct;
}

int settings_save(void) {
    if (!g_path[0]) return -1;
    settings_mark();  /* (also when it cannot be written: not tried again every frame) */
    char dir[1200];
    snprintf(dir, sizeof dir, "%s", g_path);
    char *slash = strrchr(dir, '/');
    if (slash) {
        *slash = 0;
#ifdef _WIN32
        _mkdir(dir);
#else
        mkdir(dir, 0755);
#endif
    }
    char tmp[1300];
    snprintf(tmp, sizeof tmp, "%s.tmp", g_path);
    FILE *f = fopen(tmp, "w");
    if (!f) { rt_log("settings: cannot write %s\n", tmp); return -1; }
    const settings_t *s = &g_settings;
    int li = settings_lang_index(s->language);
    char rt_exp[8], rt_gil[8], rt_jp[8];
    settings_rate_text(s->exp_rate, rt_exp, 8); settings_rate_text(s->gil_rate, rt_gil, 8); settings_rate_text(s->jp_rate, rt_jp, 8);
    char rt_drop[8], rt_steal[8];
    settings_rate_text(s->drop_rate, rt_drop, 8); settings_rate_text(s->steal_rate, rt_steal, 8);
    char rt_enc[8], rt_encb[8];
    settings_rate_text(s->encounter_rate, rt_enc, 8);
    settings_rate_text(s->encounter_back > 0 ? s->encounter_back : 100, rt_encb, 8);
    char rt_bs[8];
    settings_rate_text(s->battle_speed, rt_bs, 8);
    fprintf(f, "# Final Fantasy Dimensions (recomp) settings. F1 or the gamepad's Back button opens them in the game.\n"
               "settings_version=%d\n"
               "# language: auto (the system's), ja, en, fr, es, zh-Hans, zh-Hant, ko. Read at start-up only.\n"
               "language=%s\n"
               "# window_mode: windowed, borderless (fullscreen window), exclusive (fullscreen display mode)\n"
               "window_mode=%s\n"
               "window_width=%d\n"
               "window_height=%d\n"
               "vsync=%d\n"
               "# master volume 0..100 (music and sound effect levels are in the game's own Config menu)\n"
               "volume=%d\n"
               "pause_unfocused=%d\n"
               "# filter: original (the game's own smoothing), sharp (sharp-bilinear: crisp pixels, even sizes), nearest\n"
               "filter=%s\n"
               "# supersample: 1 (off) or 2 (draw at twice the size and average down: smoother edges)\n"
               "supersample=%d\n"
               "# post: off, crt (CRT-lite scanlines), sharp (the game at its own 640x384, scaled up sharp-bilinear)\n"
               "post=%s\n"
               "# widescreen (field, world map, menus, battles): fit (the window's shape, default), 16:9, 21:9, off (the original 5:3 picture, black bars)\n"
               "widescreen=%s\n"
               "# scaling: fit (any scale, default), pixel (whole-number scale; the game shows more around the edges; needs a window of at least 1280x768, else fit)\n"
               "scaling=%s\n"
               "# fast-forward while Tab or the right trigger is held: 2, 3 or 4 times the speed\n"
               "fast_forward_speed=%d\n"
               "# motion_smoothing: on (default: smooth movement on the map and in battles, up to the frame rate; the game itself steps at 30), off\n"
               "motion_smoothing=%s\n"
               "# controller_ui: off, auto (controller look after a pad or key press, touch look after a touch or click), on\n"
               "controller_ui=%s\n"
               "# button_glyphs: auto (the last used device), xbox, playstation, nintendo, keyboard\n"
               "button_glyphs=%s\n"
               "# window_color: the controller look's menu colour (Settings > Interface > Menu colour), R,G,B from 0 to 31 each (default 7,10,25, the classic blue)\n"
               "window_color=%d,%d,%d\n"
               "# upscale: off, scale2x, scale3x, xbr4x (pixel-art smoothing of the sprites, icons, map tiles and the title art; not text, panels or painted backgrounds)\n"
               "upscale=%s\n"
               "# battle rewards (EXP, Gil, AP = job level progress, per battle): off (none), 0.5x, 1x (default, the original), 1.5x, 2x, 2.5x, 3x, 3.5x, 4x, 5x, 6x, 8x, 10x, 12x, 16x\n"
               "exp_rate=%s\n"
               "gil_rate=%s\n"
               "ap_rate=%s\n"
               "# drop_rate (how often an enemy drops an item), steal_rate (Steal and Mug): 1x (default, the original) to 4x in steps of 0.25x\n"
               "drop_rate=%s\n"
               "steal_rate=%s\n"
               "# encounter_rate (random battles: the chance per step; scripted battles and bosses stay): off, 0.5x .. 4x in steps of 0.5x; 1x (default) = the original\n"
               "encounter_rate=%s\n"
               "# encounter_back: the rate the Random battles button (right stick) goes back to from off\n"
               "encounter_back=%s\n"
               "# battle_speed (battles only): 1x (default), 1.5x, 2x, 2.5x, 3x, 3.5x, 4x\n"
               "battle_speed=%s\n"
               "# invincible: off (default), on (party members take no HP damage; not in battles that are meant to be lost)\n"
               "invincible=%s\n",
            SETTINGS_VERSION, li < 0 ? "auto" : k_lang_tags[li], k_mode_tags[s->window_mode], s->width, s->height, s->vsync, s->volume,
            s->pause_unfocused, k_filter_tags[s->filter], s->supersample, k_post_tags[s->post], k_ws_tags[s->widescreen],
            k_scaling_tags[s->scaling], s->ff_speed, k_onoff_tags[s->motion_smoothing], k_cui_tags[s->controller_ui], k_glyph_tags[s->button_glyphs],
            s->window_color >> 10 & 31, s->window_color >> 5 & 31, s->window_color & 31, k_upscale_tags[s->upscale],
            rt_exp, rt_gil, rt_jp, rt_drop, rt_steal, rt_enc, rt_encb, rt_bs, k_onoff_tags[s->invincible]);
    fprintf(f, "# enemies_follow: off (default), on (enemies get stronger or weaker with your party's level: HP and damage, from 75%% to 150%%)\nenemies_follow=%s\n", k_onoff_tags[s->enemies_follow]);
    fprintf(f, "# job points. job_story: standard (default), none, half, 2x, 3x, 4x, 6x, 8x, 12x, 16x, shuffled, random; job_story_draw: the number shuffled and random are drawn from\n"
               "# job_free_levels: 0 to 20 (default 3), for a new game; job_raise: point (default), free; job_take_back: unused (default), all; job_drop: keep (default), forget\n"
               "job_story=%s\njob_story_draw=%u\njob_free_levels=%d\njob_raise=%s\njob_take_back=%s\njob_drop=%s\n",
            k_jstory_tags[s->job_story], s->job_story_seed, s->job_free, s->job_costs_nothing ? "free" : "point", s->job_take_all ? "all" : "unused", s->job_forget ? "forget" : "keep");
    fprintf(f, "# save_anywhere: off (default, the original), on (save and resume anywhere but in battles, talks, on a chocobo or ship, and in a run)\nsave_anywhere=%s\n", k_onoff_tags[s->save_anywhere]);
    fprintf(f, "# any_job: off (default), on (cheat: the heroes may take the other side's jobs too; off again = they become Jobless)\nany_job=%s\n", k_onoff_tags[s->any_job]);
    fprintf(f, "# battle_windows: compact (default: the battle windows keep Fit's layout with Pixel-perfect), full (spread to the screen edges)\n"
               "battle_windows=%s\n# battle_position: standard (default), lower (closer to the bottom edge)\nbattle_position=%s\n"
               "# battle_size: standard (default), large (with Pixel-perfect: the battle windows as big as with Fit)\nbattle_size=%s\n",
            k_bwidth_tags[s->battle_full != 0], k_bpos_tags[s->battle_lower != 0], k_bsize_tags[s->battle_large != 0]);
    fprintf(f, "# dialog_windows: compact (default: the message window keeps Fit's width with Pixel-perfect), full (spread to the screen edges)\n"
               "dialog_windows=%s\n# dialog_position: standard (default), lower (closer to the bottom edge)\ndialog_position=%s\n"
               "# dialog_size: standard (default), large (with Pixel-perfect: the message window about as big as with Fit)\ndialog_size=%s\n",
            k_bwidth_tags[s->dialog_full != 0], k_bpos_tags[s->dialog_lower != 0], k_bsize_tags[s->dialog_large != 0]);
    fprintf(f, "# dialog_portraits: the speaker's face in the message window, when the art pack has a picture of them: off, small (default), medium, large\n"
               "dialog_portraits=%s\n", k_tface_tags[clampi(s->dialog_portraits, 0, TALK_FACES - 1)]);
    fprintf(f, "# talk_name: box (default: the speaker's name in a box above the message window), inside (the first line in the window)\ntalk_name=%s\n"
               "# talk_portrait_place: inside (default: the face is in the window), outside (it leans out on the left)\ntalk_portrait_place=%s\n"
               "# talk_height (with talk_name=inside): low, middle (default), high\ntalk_height=%s\n",
            k_tname_tags[s->talk_inside != 0], k_tplace_tags[s->talk_outside != 0], k_theight_tags[clampi(s->talk_height, 0, TALK_HEIGHTS - 1)]);
    fprintf(f, "# message_text: instant (default: whole pages, as the game), slow, normal, fast (the text of talks comes letter by letter: 15, 30, 60 a second)\n"
               "message_text=%s\n", k_mtext_tags[clampi(s->message_text, 0, TT_SPEEDS - 1)]);
    fprintf(f, "# music_resume: on (default: after a battle the area's music goes on from where it was), off (it starts over, as the original)\n"
               "music_resume=%s\n", k_onoff_tags[s->music_resume != 0]);
    fprintf(f, "# run_code: on (default: during a run of Dimensional Rifts its code stands small in the lower left corner), off\nrun_code=%s\n", k_onoff_tags[s->run_code != 0]);
    fprintf(f, "# menu_portraits: the members in the controller look's menu pages: sprites (the game's), pixel (default: small pixel portraits), hd (large portraits); portraits only when the art pack has them\n"
               "menu_portraits=%s\n", k_faces_tags[s->menu_portraits]);
    static const char *const show[4] = {"defeated", "met", "story", "all"};
    fprintf(f, "# bestiary_show: which monsters it shows: defeated, met (default), story (met, and what the save proves), all\n"
               "# bestiary_view: compact (default), big: the one used last. bestiary_notice: on (default), off: a line after a battle with a new monster\n"
               "bestiary_show=%s\nbestiary_view=%s\nbestiary_notice=%s\n", show[s->bestiary_show & 3], s->bestiary_view ? "big" : "compact", s->bestiary_notice ? "on" : "off");
    fprintf(f, "# update_look: ask (default: the question comes on the title), yes (look for a new version once a day), no (never). The game writes the other three by itself\n"
               "update_look=%s\nupdate_last=%d\nupdate_skip=%s\nupdate_failed=%s\n", s->update_look == 1 ? "yes" : s->update_look == 2 ? "no" : "ask", s->update_last, s->update_skip, s->update_failed);
    fprintf(f, "# mini_map_place: standard (default: where the game puts it), top_left, top_right, bottom_left, bottom_right (the two lower ones only without touch controls)\n"
               "mini_map_place=%s\n# mini_map_size: in percent: 75, 100 (default), 125, 150\nmini_map_size=%d\n"
               "# mini_map_area: 4:3, 16:9 (default: at the edge of a 16:9 picture, as the buttons), full (at the window's edge)\nmini_map_area=%s\n",
            k_mmplace_tags[s->mini_map_place > 0 && s->mini_map_place < MM_PLACES ? s->mini_map_place : 0], s->mini_map_size,
            k_mmarea_tags[s->mini_map_area >= 0 && s->mini_map_area < MM_AREAS ? s->mini_map_area : MM_AREA_16_9]);
    fprintf(f, "# menu_sounds: on (default: a sound when you move, choose or go back in a menu), off (silent)\nmenu_sounds=%s\n", k_onoff_tags[s->menu_sounds != 0]);
    fprintf(f, "# difficulty: easy (enemy HP x0.75, damage to the party x0.5), normal (default, the original), hard (x1.5 / x1.5);\n"
               "# not in battles that are meant to be lost\n"
               "difficulty=%s\n"
               "# level_cap: 99 (default, the original), 150, 255 (levels past 99 keep growing; max HP / MP up to 32767 / 9999; past about\n"
               "# 200 the 255 stat cap limits the gain)\n"
               "level_cap=%d\n"
               "# always_run: off (default: hold B, the left trigger or Shift to sprint on the field and the world map), on (always sprint)\n"
               "always_run=%s\n"
               "# field_zoom: off (default), 1.25, 1.5 (towns, dungeons and the world map show more around the player; menus, battles and the\n"
               "# on-screen buttons keep their size)\n"
               "field_zoom=%s\n"
               "# low_latency: on, off (with vsync, each picture is shown sooner where the display offers it; default on, Android off)\n"
               "low_latency=%s\n"
               "# frame_rate: 60 (default), any number from 30 to 500, display (the display's own rate); the game's logic stays 30 per second,\n"
               "# motion smoothing fills the frames in between\n"
               "frame_rate=%s\n"
               "# turn_marker: auto (default: above the head in the controller look, side in the touch look), side (the original: the triangle left of the member whose turn it is), above (above the head, pointing down)\n"
               "turn_marker=%s\n"
               "# ff_mode: hold (default: fast-forward while Tab / the right trigger / the touch FF button is held), toggle (each press turns it on or off)\n"
               "ff_mode=%s\n"
               "# touch_controls (Android): off, auto (default: the on-screen gamepad until a gamepad is used, back at the next touch), on\n"
               "touch_controls=%s\n"
               "# touch_size (Android): the on-screen gamepad's size in percent: 70, 85, 100 (default), 115, 130, 150\n"
               "touch_size=%d\n"
               "# touch_movement (Android): stick (default: the on-screen analog stick), dpad (an on-screen d-pad: real d-pad presses, 8 ways)\n"
               "touch_movement=%s\n"
               "# touch_battle (Android): auto (default: in a battle in the touch look only the on-screen buttons it needs), all (every button; battles have the controller look)\n"
               "touch_battle=%s\n"
               "# touch_menus (Android): auto (default: on a menu page only the on-screen buttons it needs, in a row under the page; none in the touch look), all (A, B, X and Y on every menu page)\n"
               "touch_menus=%s\n", k_difficulty_tags[s->difficulty], s->level_cap, k_onoff_tags[s->always_run], k_fzoom_tags[s->field_zoom],
            k_onoff_tags[s->low_latency], frame_rate_tag(s->frame_rate), s->turn_marker == 1 ? "above" : s->turn_marker == 0 ? "side" : "auto", s->ff_mode ? "toggle" : "hold", k_cui_tags[s->touch_controls], s->touch_size, s->touch_dpad ? "dpad" : "stick", s->touch_battle ? "all" : "auto", s->touch_menus ? "all" : "auto");
    fprintf(f, "# pixel_mode: off (default), on (W41: the Final Fantasy Legends (i-mode) art you imported, where it covers the HD Redrawn art)\n"
               "pixel_mode=%s\n", k_onoff_tags[s->pixel_mode]);
    fprintf(f, "# font: game (default), custom (the game's text in the font you imported; characters it lacks use the game's font; from the next start)\n"
               "font=%s\n"
               "# menu_style: original, imode-thin, imode-thick (the i-mode menu styles in the pixel art you imported, with Pixel mode; the first import with them sets imode-thin)\n"
               "menu_style=%s\n", s->font_custom ? "custom" : "game", k_mstyle_tags[s->menu_style >= 0 && s->menu_style <= 2 ? s->menu_style : 0]);
    fprintf(f, "# pixel_preset: written for older versions (full, characters, custom); the Art row follows the pixel_source lines\n"
               "pixel_preset=%s\n# pixel_source_<category>: pixel (your art where you have it, else the i-mode art, then the HD Redrawn art), set:<id> (one art set, set:mixed or set:imode), original (the HD Redrawn art)\n"
               "# pixel_source_characters: the field, the battle, the menus and the save list (older files: pixel_source_fieldchr)\n", k_pxpreset_tags[s->pix_preset % 3]);
    for (int c = 1; c < PXC_COUNT; c++)
        if (c != PXC_BATTLECHR && c != PXC_PORTRAIT)
            fprintf(f, "pixel_source_%s=%s%s\n", c == PXC_FIELDCHR ? "characters" : k_pxcat_tags[c],
                    s->pix_src[c] == PXS_ORIG ? "original" : s->pix_src[c] == PXS_SET ? "set:" : "pixel", s->pix_src[c] == PXS_SET ? s->pix_set[c] : "");
    for (int c = 1, head = 0; c < PXC_COUNT; c++)
        if (c != PXC_BATTLECHR && c != PXC_PORTRAIT && s->pix_before[c][0]) {
            if (!head++) fprintf(f, "# pixel_before_<category>: with set:own (your own pictures), what shows where you have none: the choice before you added them\n");
            fprintf(f, "pixel_before_%s=%s\n", c == PXC_FIELDCHR ? "characters" : k_pxcat_tags[c], s->pix_before[c]);
        }
    fprintf(f, "# pixel_missing_art: original (default: the HD Redrawn art as it is), half (half-size HD Redrawn stand-ins)\npixel_missing_art=%s\n"
               "# pixel_grid: sharp (default: moves in whole pixel-art pixels), smooth\npixel_grid=%s\n"
               "# pixel_field_zoom: off (default), 1.25, 1.5 (the field zoom while Pixel mode is on; field_zoom is not used then)\npixel_field_zoom=%s\n"
               "# pixel_mode_pixel_perfect: off (default: Pixel mode uses scaling), on (whole-number pixels while Pixel mode is on, as scaling=pixel; the HD Redrawn art keeps scaling)\npixel_mode_pixel_perfect=%s\n"
               "# pixel_map_variants: on (default), off\npixel_map_variants=%s\n"
               "# pixel_colours: imode (default: the 2010 colours), 1.2.0 (the HD Redrawn art's colours where they differ; made by the pixel art import)\npixel_colours=%s\n",
            s->pix_missing ? "half" : "original", s->pix_smooth ? "smooth" : "sharp", k_fzoom_tags[s->pix_zoom], s->pix_perfect ? "on" : "off",
            s->pix_novariants ? "off" : "on", s->pix_c120 ? "1.2.0" : "imode");
    remap_write(f);
    if (fflush(f) != 0) { fclose(f); remove(tmp); return -1; }
#ifdef _WIN32
    _commit(_fileno(f));
#else
    fsync(fileno(f));
#endif
    if (fclose(f) != 0) { remove(tmp); return -1; }
    /* Fable 1.6: replace in one step (no remove() first: a crash between the two left no settings.ini) */
#ifdef _WIN32
    if (win32_replace(tmp, g_path) != 0) { rt_log("settings: cannot replace %s\n", g_path); remove(tmp); return -1; }
#else
    if (rename(tmp, g_path) != 0) { rt_log("settings: cannot rename %s\n", tmp); remove(tmp); return -1; }
#endif
    return 0;
}


/* W41: a zoom makes the pixels of the 2010 art (2 units each) uneven, so Pixel mode has a zoom of its own, standard Off. B 12-19: with your own art only
 * (no i-mode art) too, the condition of the settings' rows (settings_ui.c pix_available) */
int settings_pixel_zoom(const settings_t *s) {
    const char *pd = getenv("FFD_PIXEL_DIR"), *cd = getenv("FFD_CUSTOM_DIR"), *sd = getenv("FFD_SETS_DIR");
    return s->pixel_mode && ((pd && *pd) || (((cd && *cd) || (sd && *sd)) && s->custom_assets));
}
int settings_field_zoom(const settings_t *s) {
    const int z = settings_pixel_zoom(s) ? s->pix_zoom : s->field_zoom;
    return z > 0 && z < FZ_COUNT ? z : FZ_OFF;
}
/* owner 12-25 ("a way to enable pixel perfect in pixel mode kinda like the zoom feature"): Pixel mode's own switch. On = pixel while Pixel mode draws
 * with its art (the zoom's condition); the HD Redrawn art keeps Display's Picture size. Everything that lays the picture out asks here */
int settings_scaling(const settings_t *s) {
    return s->scaling == SC_PIXEL || (s->pix_perfect && settings_pixel_zoom(s)) ? SC_PIXEL : SC_FIT;
}
void settings_apply_enhancements(void) {
    const settings_t *s = &g_settings;
    gl1_set_image_options(s->filter, s->supersample, s->post);
    gl1_set_upscale(s->upscale);
    static const float aspect[WS_COUNT] = {0, 16.0f / 9, 21.0f / 9, -1};  /* -1 = the window's */
    gl1_set_field_zoom(k_fzoom_factor[settings_field_zoom(s)]);
    gl1_set_low_latency(s->low_latency);  /* before the aspect too: the zoom needs the hooks with widescreen off */
    rt_turnmark_set(s->turn_marker);  /* before the aspect: rt_widescreen_set turns the hooks on for it too */
    gl1_set_pixel(settings_scaling(s) == SC_PIXEL);  /* before the aspect: rt_widescreen_set turns the hooks on for pixel too */
    pixpack_custom(s->custom_assets);
    for (int c = 1; c < PXC_COUNT; c++) {  /* issue #17: live (pixpack_refresh) */
        int bs;
        const char *base = settings_own_base(s, c, &bs);
        pixpack_own_base(c, bs, base);
        pixpack_source(c, s->pix_src[c], settings_art_set(s, c));
    }
    pixpack_rule(0); pixpack_grid(!s->pix_smooth); pixpack_variants(!s->pix_novariants); pixpack_colours(s->pix_c120);  /* owner 12-19 rule rows */
    if (!getenv("FFD_PIX_RULE")) pixpack_halfsize(s->pix_missing);
    pixpack_menu_style(s->menu_style);  /* owner 12-19: latched when the UI sheet loads (from the next start) */  /* owner 12-18: the custom art layer (FFD_CUSTOM_DIR) on / off, before pixpack_setting */
    font_custom_set(s->font_custom, 0);  /* the custom font (FFD_FONT_FILE): live (W 12-20, font.c) */
    pixpack_setting(s->pixel_mode);  /* W41 Pixel mode: before the aspect too (its upload hook) */
    interp_core_set(s->motion_smoothing);  /* before the aspect: the effects' draw hook (enhance.c) */
    g_mm_place = s->mini_map_place; g_mm_size = s->mini_map_size; g_mm_area = s->mini_map_area;  /* before the aspect: its call works out whether the hooks run (enhance.c) */
    g_talk = (talk_set_t){s->talk_inside != 0, clampi(s->dialog_portraits, 0, TALK_FACES - 1), s->talk_outside != 0, clampi(s->talk_height, 0, TALK_HEIGHTS - 1)};  /* before the aspect: its call works out whether the message hooks run (enhance.c) */
    g_msg_typed = clampi(s->message_text, 0, TT_SPEEDS - 1);
    rt_widescreen_set(aspect[s->widescreen]);
    rt_ff_set_speed(s->ff_speed);
    rt_ff_set_mode(s->ff_mode);
    game_rules_apply();  /* EXP .. always run, battle speed: the settings, or the rules of a run */
    bgmres_enable(s->music_resume);
    g_menu_faces = s->menu_portraits;  /* live: the pages change at the next frame (runtime/portraits.c) */
    g_bui_full = s->battle_full != 0; g_bui_lower = s->battle_lower != 0; g_bui_large = s->battle_large != 0;
    g_dlg_full = s->dialog_full != 0; g_dlg_lower = s->dialog_lower != 0; g_dlg_large = s->dialog_large != 0;
    keys_set_deadzone(remap_deadzone_pct / 100.0f);
    ctrlui_configure(s->controller_ui, s->button_glyphs);
#ifdef __ANDROID__
    ctrlui_battle_all(s->touch_battle && s->touch_controls);  /* only where the on-screen gamepad exists */
#else
    ctrlui_battle_all(s->touch_battle && s->touch_controls && test_getenv("FFD_TEST_TOUCH_ROWS"));
#endif
    ctrlui_menus_all(s->touch_menus);
    ctrlui_window_color(s->window_color);
}
