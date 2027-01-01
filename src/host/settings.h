/* Host settings (window host only): settings.ini in the data folder, see settings.c and docs/NOTES.md "Settings". */
#pragma once

enum { WM_WINDOWED, WM_BORDERLESS, WM_EXCLUSIVE, WM_COUNT };

/* Low latency's default when settings.ini has no low_latency key (an explicit value is kept). Owner 12-12 from M's RP5 numbers:
 * Mailbox there gave 42-70 frames over 20 ms per 300 (Fifo 8-17) and 1.1.3 58.6 fps, so Android starts with it off. */
#ifdef __ANDROID__
#define LOW_LATENCY_DEFAULT 0
#else
#define LOW_LATENCY_DEFAULT 1
#endif

#define WINDOW_COLOR_DEFAULT (7 << 10 | 10 << 5 | 25)  /* the classic blue (style A) */


typedef struct {
    int language;        /* -1 = the system language (settings_os_language), else a getLanguage code 0 1 2 6 7 8 */
    int window_mode;     /* WM_* */
    int width, height;   /* window size in windowed mode; the display mode closest to it in exclusive fullscreen */
    int vsync;
    int volume;          /* master volume, percent 0..100 */
    int music_resume;    /* issue #15 (v0.6.1): 1 (default) = after a battle the area's song goes on where it was; 0 = from the top, as the original */
    int run_code;        /* 1 (default) = during a run its code stands small in the lower left corner (runmark.c, owner 12-23) */
    int menu_portraits;  /* what the controller look's menu pages show of the members (runtime/portraits.h): PT_SPRITES, PT_PIXEL (default) or PT_HD; without an art pack that has them, the sprites */
    int menu_sounds;     /* 1 (default) = a sound for moving, choosing and going back in menus (the game's and ours); 0 = silent (owner 12-23) */
    int pause_unfocused; /* pause the game and its sound while the window is in the background */
    /* enhancements (gen 13; docs/NOTES.md "Image options", "Fast-forward", "Widescreen"); 0 = the original everywhere */
    int filter;          /* GL1_FILTER_*: original (the game's), sharp (sharp-bilinear), nearest */
    int supersample;     /* 1 off, 2 = render at 2x and average down */
    int post;            /* GL1_POST_*: off, crt (CRT-lite scanlines), sharp (640x384 picture, sharp-bilinear upscale) */
    int widescreen;      /* WS_* (field) */
    int scaling;         /* SC_*: fit (any scale), pixel (whole scale k, the canvas = window / k: more of the game; docs/PIXEL-PERFECT-PLAN.md) */
    int ff_speed;        /* fast-forward speed while the key is held: 2, 3 or 4 */
    int controller_ui;   /* CTRLUI_OFF / AUTO / ON (docs/CONTROLLER-UI.md) */
    int button_glyphs;   /* BG_*: auto, xbox, playstation, nintendo, keyboard */
    int window_color;    /* #11 (owner 12-13): controller-look window colour, r << 10 | g << 5 | b, 0..31 each (WINDOW_COLOR_DEFAULT) */
    int upscale;         /* UP_*: sprite upscaler off / scale2x / scale3x (docs/NOTES.md "Graphics A step 2") */
    int motion_smoothing;  /* 0 off, 1 on (settings_load default, owner 12-11): field drawn at 60 fps between logic steps (interp_core.c); FFD_MOTION_SMOOTH pins it */
    int drop_rate, steal_rate;  /* percent, steps of runtime/lootrate.h */
    int exp_rate, gil_rate, jp_rate;
    int encounter_rate;
    int encounter_back;  /* the rate Random battles On goes back to (placebtn.c) */
    int battle_speed;    /* percent: 100 (default), 150, 200, 300, 400; battles only (src/runtime/battle_speed.c, worker W) */
    int invincible;      /* 0 off (default), 1 on: party members take no HP damage (rewards.h) */  /* random battles in percent: 100 (default, the original), 50, 25, 0 = off (rewards.h) */  /* battle reward rates in percent: 50..400 in steps of 50, 100 = the original (owner 12-11, rewards.c) */
    int difficulty;      /* owner 12-12: 0 easy, 1 normal (default, the original), 2 hard (rewards.h) */
    int level_cap;       /* owner v0.1.1: 99 (default, the original), 150, 255 (rewards.h levelcap_*) */
    int battle_full, battle_lower, battle_large;  /* owner 12-18, F1 Display: the battle windows Full width (Pixel-perfect), Lower, Large (Pixel-perfect); 0 = Compact / Standard / Standard */
    int dialog_portraits;  /* the speaker's face in the message window when the art pack has one (runtime/dlgfaces.h): runtime/talkbox.h TALK_FACE_*, 0 off, 1 small (default; 0.9.3 to 0.9.7: "on"), 2 medium, 3 large */
    int talk_inside, talk_outside, talk_height;  /* 0.9.7.5, Settings > Interface > Dialog windows (runtime/talkbox.h): 1 = the name in the window (0: its own box, the game's); 1 = the face leans out on the left; TALK_LOW / MIDDLE (default) / HIGH */
    int message_text;    /* 0.9.7.5, Settings > Interface > Dialog windows > Text: 0 (default) = whole pages at once, as the game; 1 / 2 / 3 = letter by letter, slow / normal / fast (runtime/talktype.h TT_*) */
    int dialog_full, dialog_lower, dialog_large;  /* owner 12-18, F1 Display: the field message window Full width / Lower / Large, as the battle rows; 0 = Compact / Standard / Standard */
    int pixel_mode;      /* W41: 1 = draw the player's imported 2010 FF Legends art (pixpack.c; needs <data dir>/pixel2010) */
    int custom_assets;   /* owner 12-18: 1 (default) = the player's custom art (<data dir>/custom/art) over the i-mode pack, with Pixel mode on */
    int pix_preset;      /* owner 12-19 / issue #17: 0 Full (all Auto), 1 Characters (field + party pixel, the rest 1.2.0), 2 Custom */
    int pix_src[11];     /* owner 12-20: per category (pixpack.h PXC_*) PXS_AUTO = Pixel art (your art, else i-mode), PXS_ORIG = 1.2.0 */
    char pix_set[11][24];  /* 12-22: with PXS_SET: the art set's id (artsets.h; "mixed", "imode"), "" else */
    char pix_before[11][30];  /* 12-26: with pix_set "own": what was chosen before the player's own art came ("original", "pixel", "set:<id>"; "" = nothing) */
    int pix_perfect;     /* owner 12-25: 1 = whole-number pixels while Pixel mode draws with its art, whatever Display's Picture size says (settings_scaling) */
    int pix_missing, pix_smooth, pix_zoom, pix_novariants, pix_c120;  /* pix_c120: Colours "1.2.0 where they differ" (owner 12-20) */  /* owner 12-19 rule rows: map switch rule 0..2, half size, smooth motion (no 2-unit grid), the field zoom in Pixel mode (FZ_*, owner 12-23: its own, not Display's), variants off */
    int menu_style;      /* owner 12-19: 0 Original 1.2.0, 1 i-mode thin, 2 i-mode thick (custom/styles, from Import custom assets; Pixel mode; next start) */
    int font_custom;     /* owner 12-18: 1 = the game's text in the player's imported font (<data dir>/custom/fonts), from the next start */
    int enemies_follow;  /* 1 = enemies get stronger or weaker with the party's level (rewards.h follow_*) */
    /* job points (runtime/jobwork.h). All of them 0 / 3 = the game's own way */
    int job_story;             /* the story's points: JP_STORY_* */
    unsigned job_story_seed;   /* what Shuffled and Random are drawn from: drawn when one of them is chosen, counts for every save */
    int job_free;              /* the levels each job of a new game can reach without points, 0 .. 20 */
    int job_costs_nothing;     /* 1 = raising a job is free */
    int job_take_all;          /* 1 = points for levels a job already has can be taken back too */
    int job_forget;            /* 1 = a job that drops takes its abilities along */
    int save_anywhere;   /* 1 = a normal save without a save point (runtime/savelimit.h) */
    int any_job;         /* cheat: 1 = the heroes may take the other side's jobs too (runtime/anyjob.h) */
    int always_run;      /* owner 12-12: 1 = walk at run speed without holding the run button (rewards.h run_*) */
    int field_zoom;      /* FZ_*: field zoom-out off / 1.25x / 1.5x (owner 12-12, docs/FIELD-ZOOM.md) */
    int bestiary_view;     /* 0 the compact view, 1 the big one: the one used last (beastpage.h) */
    int bestiary_show;     /* what the bestiary's list shows: runtime/bestiary.h BST_SHOW_* (defeated, met, met + story, all); default met */
    int update_look;       /* "Look for updates": 0 not asked yet, 1 yes, 2 no. This and the next three are written by update.c only */
    int update_last;       /* the day of the last look (days since 1970); 0 = never */
    char update_skip[24], update_failed[24];  /* versions: the player skipped it; it did not work here (no mark on the title for either) */
    int bestiary_notice;   /* owner 12-28: a line after a battle with a monster that is new in it; default on */
    int mini_map_place;  /* owner 12-26: runtime/minimap.h MM_*: 0 Standard (the game's place), 1 top left, 2 top right, 3 bottom left, 4 bottom right */
    int mini_map_size;   /* in percent: 75, 100 (default), 125, 150 */
    int mini_map_area;   /* owner 12-26: MM_AREA_*: 0 4:3, 1 16:9 (default, as before), 2 the whole width */
    int turn_marker;     /* owner 12-13 (BACKLOG #10): 0 side (the original), 1 above the head, pointing down, 2 auto (default, owner 12-14): above in the controller look, side in the touch look */
    int ff_mode;         /* owner 12-13 (issue #4): 0 hold (default, the original behaviour), 1 toggle */
    int touch_controls;  /* v0.1.2 (owner): Android on-screen gamepad, 0 off / 1 auto (default: until a pad is used) / 2 on (docs/TOUCH-CONTROLS.md) */
    int touch_size;      /* its size in percent: 70, 85, 100 (default), 115, 130, 150 */
    int touch_dpad;      /* v0.3.0 (issue #7): its movement control, 0 the analog stick (default), 1 a d-pad (real d-pad buttons) */
    int touch_menus;     /* owner 12-25 (0.9.2): Buttons in menus, 0 auto (default: on a menu page only the on-screen buttons it needs; none in the touch look), 1 all */
    int touch_battle;    /* owner 12-24: Buttons in battle, 0 auto (default: in the touch look only the ones a battle needs), 1 all (battles in the controller look) */
    int frame_rate;      /* v0.5.0: frames per second the host presents: 60 (default), 30 to 500 (ratelist.h: what the row offers), or 0 = the display's rate */
    int low_latency;     /* 1 / 0: with vsync, the Mailbox present mode where the display offers it (owner 12-12, gl1.h); default
                          * LOW_LATENCY_DEFAULT: on for the desktop, OFF on Android (owner 12-12: Mailbox paced worse on the RP5) */
} settings_t;

enum { FZ_OFF, FZ_125, FZ_150, FZ_COUNT };
extern const char *const k_fzoom_tags[FZ_COUNT];
extern const float k_fzoom_factor[FZ_COUNT];
int settings_pixel_zoom(const settings_t *s);  /* 1 = Pixel mode draws with its art: its own zoom (pix_zoom) counts */
int settings_field_zoom(const settings_t *s);  /* the zoom that counts, FZ_* */
int settings_scaling(const settings_t *s);  /* the Picture size that counts, SC_*: Display's, or pixel with Pixel mode's own "Pixel-perfect" on (pix_perfect) */
enum { UP_OFF, UP_2X, UP_3X, UP_XBR4X, UP_XBRZ3X, UP_XBRZ4X, UP_COUNT };  /* xBRZ: owner 12-12 (GPL-3.0, src/third_party/xbrz) */
enum { WS_OFF, WS_16_9, WS_21_9, WS_FIT, WS_COUNT };
enum { SC_FIT, SC_PIXEL, SC_COUNT };
enum { BG_AUTO, BG_XBOX, BG_PLAYSTATION, BG_NINTENDO, BG_KEYBOARD, BG_COUNT };

extern settings_t g_settings;

#define LANG_COUNT 7
extern const int k_lang_codes[LANG_COUNT];         /* 0 ja, 1 en, 2 fr, 5 es, 6 zh-Hans, 7 zh-Hant, 8 ko */
extern const char *const k_lang_names[LANG_COUNT]; /* each in its own language */
extern const char *const k_lang_tags[LANG_COUNT];  /* ja en fr es zh-Hans zh-Hant ko (settings.ini values) */
/* Spanish (GitHub issue #3, translation by joseas): the game's own getLanguage code for Spanish, which has no text in the data. The
 * engine starts in English (code 1) and the language pack replaces the English text (src/runtime/langpack.c). */
#define LANG_ES 5
static inline int settings_engine_language(int code) { return code == LANG_ES ? 1 : code; }

/* Read path (missing file or keys = defaults). Remembers path for settings_save. */
void settings_load(const char *path);
const char *settings_art_set(const settings_t *s, int c);  /* the art set category c shows */
/* the player's own set (PXSET_OWN): what category c shows where it has no picture: *src PXS_ORIG, or the art set returned */
const char *settings_own_base(const settings_t *s, int c, int *src);
/* after an import of the player's own pictures: the kinds (bits 1 << PXC_*) in fresh show the own set from now on, and what was chosen is kept for its
 * gaps; those in moved (own pictures of an older version, put into the own set) only where they were what showed. 1 = a choice changed */
int settings_own_import(settings_t *s, unsigned fresh, unsigned moved);
int settings_own_gone(settings_t *s);  /* the own set was removed: the choices of before. 1 = a choice changed */
void settings_pix_characters(settings_t *s);  /* the Characters row's choice for the field, battle and menu characters */
void settings_pix_kinds(int (*has)(int c));       /* the menu's answer: does the player's art have pictures of kind c (PXC_*)? */
int settings_pix_kind(int c);                     /* 1 = it has, or nobody can tell: the kind counts for the preset and the look */
int settings_pix_preset_of(const settings_t *s);  /* 0 Full, 1 Characters only, 2 Custom: what the Art source rows make */
/* Write the file (atomically: a temporary file renamed over it). Returns 0 on success. */
int settings_save(void);
void settings_mark(void);      /* the values are what the file should hold now (settings_save marks too) */
int settings_changed(void);    /* 1 = something is not as it was at the last mark */
void settings_set_path(const char *path);  /* where settings_save writes from now on (a data folder move) */
extern int g_settings_migrated;  /* settings_load changed an old file (widescreen off -> fit, 12-10): window hosts call settings_save once */
/* The system's preferred language mapped to the game's six (SDL_GetPreferredLocales), else 1 (English). */
int settings_os_language(void);
/* g_settings.language, or the system language for auto */
int settings_language(void);
/* index into k_lang_* for a getLanguage code, -1 if none */
int settings_lang_index(int code);
/* Push the enhancement settings to the renderer and the runtime (call after settings_load and after each change). */
void settings_apply_enhancements(void);
void settings_rate_text(int pct, char *out, int n);  /* 50 -> "0.5x", 100 -> "1x", 150 -> "1.5x" */
extern const char *const k_difficulty_tags[3];
extern const char *const k_pxpreset_tags[3], *const k_pxcat_tags[11];
extern const char *const k_filter_tags[3], *const k_post_tags[3], *const k_ws_tags[WS_COUNT], *const k_upscale_tags[UP_COUNT], *const k_onoff_tags[2], *const k_scaling_tags[SC_COUNT];
