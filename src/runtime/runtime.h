/* Host-side runtime API (not included by generated code). */
#pragma once
#include "ffd_rt.h"
#include <stdio.h>
#include "../../build/gen/funcs.h"

void rt_log(const char *fmt, ...);
void rt_fatal(const char *fmt, ...) __attribute__((noreturn));
/* A message for the player, then exit(1): stderr, and the window host's message box (rt_error_hook) if set. */
void rt_error_exit(const char *title, const char *fmt, ...) __attribute__((noreturn));
extern void (*rt_error_hook)(const char *title, const char *msg);
int rt_no_dialogs(void);  /* FFD_NO_DIALOGS: no system dialogs (src/runtime/saves.h) */
extern int g_trace_imports;

uint64_t host_thunk(guest_fn fn, const char *name);
const char *thunk_name(uint64_t addr);
#define THUNK(fn) host_thunk(fn, #fn)

ctx_t *ctx_new(void);
ctx_t *ctx_current(void);
void ctx_set_current(ctx_t *c);
uint64_t guest_call(ctx_t *c, uint64_t addr, int n, const uint64_t *args);

int image_load(const char *path);
void image_run_init_array(ctx_t *c);
uint64_t import_resolve(const char *name, int is_object);
uint64_t image_symbol(const char *name);
void jni_set_paths(const char *files, const char *storage, const char *res);
const char *jni_files_dir(void);
/* Save files (saves.c): crash-safe writes behind the guest's fopen/fclose, and the folder check before the game
 * starts (-1 with a message for the player in err). */
const char *saves_dir_for_game(int slot, const char *dir);  /* saves.h */
FILE *saves_fopen(const char *path, const char *mode);
int saves_fclose(FILE *f, int *rc);
int saves_check_dir(const char *dir, char *err, size_t en);
void jni_set_obb(const char *obb);
void jni_press_back(void);       /* Android back key (Escape on desktop) */
/* getLanguage value (0 ja, 1 en, 2 fr, 6 zh-Hans, 7 zh-Hant, 8 ko; docs/decomp/TEXT.md). Set before game_init (the game
 * reads it once at boot) and before the first text is drawn. FFD_LANG, if set, wins. Default 1 (English). */
void jni_set_language(int lang);
/* Name entry text box (MainActivity.createEditText). A host with a text box sets jni_edit_open; the box stays
 * open (isEditTextExec true) until the host calls jni_edit_close with the result (OK) or NULL (Cancel = the
 * default). Without a host box (headless) it closes at once with the default, or FFD_NAME. */
extern void (*jni_edit_open)(const char *def, int max_len);
void jni_edit_close(const char *result);
extern int g_hook_frame, g_hook_log;

/* Keyboard / gamepad on the field (keys.c). KEY_* = the slide pad's CalcDir codes. Sources are OR-ed, so a key
 * released on one device does not cancel the same direction held on another. */
enum { KEY_UP = 1, KEY_DOWN = 2, KEY_LEFT = 4, KEY_RIGHT = 8 };
enum { KEYS_KEYBOARD, KEYS_GAMEPAD, KEYS_SCRIPT, KEYS_SOURCES };
void keys_dir(int src, int key, int down);
uint32_t keys_walk_keybit(void);  /* B36: one held App+0x2c d-pad bit for the current pad/keyboard direction, 0 = none */
void keys_set_deadzone(float d);  /* 0.10..0.50 (owner 12-12 Controls row); default 0.25 */
float keys_deadzone(void);
void keys_stick(float x, float y);  /* left stick, -1..1 each, y down; dead zone 0.25, turn only up to 0.6, then walk */
void keys_release_all(void);        /* focus lost */
int keys_answer(int frame, int *dir, int *sub, float *mag);  /* CalcDir / CalcSubDir answer while a key or the stick is held; 0 = none */

/* Gamepad UI (padui.c; docs/NOTES.md "Gamepad UI"): buttons -> the game's keypad bits, or a focus frame + taps on
 * touch-only screens. Directions also walk on the field (keys_dir above). Hosts map their keys/buttons to PB_*. */
enum { PB_UP, PB_DOWN, PB_LEFT, PB_RIGHT, PB_A, PB_B, PB_X, PB_L, PB_R, PB_START, PB_Y, PB_COUNT, PB_STICK2 = PB_COUNT /* prompt bar only: the right stick glyph */,
       PB_AUTO, PB_NEXT, PB_ALL /* prompt bar only: the button of Auto, of the next hero, of one / all (remap.h RM_AUTO, RM_NEXT, RM_ALL) */ };
void padui_button(int src, int b, int down);  /* src = KEYS_KEYBOARD / KEYS_GAMEPAD / KEYS_SCRIPT */
/* freed.c: the guest frees the block p .. p + n (imports_libc.c / shims_libc.c, just before it is freed; host = where it is in this process).
 * The tables below drop what they keep inside it and return how many entries that were */
void rt_guest_freed(uint64_t p, size_t n, const void *host);
void rt_freed_alloc(void);                    /* after every allocation of the guest, before it gets the address */
void rt_freed_frame(void);                    /* the game thread, once a frame: what other threads freed */
int padui_freed(uint64_t p, size_t n);        /* padui.c: widgets recorded in the tick, the Config rows, the focus */
int rt_enhance_freed(uint64_t p, size_t n);   /* enhance.c / enhance113.c: anchored items */
int ctrlui_freed(uint64_t p, size_t n);       /* ctrlui_hooks.c: the lists it docks, moves or marks */
int cmdlay_freed(uint64_t p, size_t n);       /* cmdlay.c: the main page's two lists */
void padui_stick2(float x, float y);          /* right stick (step 6h): world-map viewer pan */
void padui_stick2_key(int dir, int down);     /* keyboard I J K L = right stick up / left / down / right (dir = PB_UP..PB_RIGHT) */
void padui_stick(float x, float y);           /* left stick: walking (keys_stick) and a d-pad for menus */
void padui_stick_held(float x, float y);      /* where the stick is when a page of ours closes: still held, so no press for the game (the title began its slide) */
void padui_release_all(void);                 /* focus lost */
void padui_pointer(void);                     /* mouse/touch used: hide the focus frame until the next pad press */
void padui_surface(int w, int h);             /* surface size in pixels (sizeChange) */
void padui_frame(void);                       /* before each render() */
void padui_draw(void);                        /* after render(), before the frame is finished */
void padui_tick(void);                        /* Java getKeyEvent: one logic tick starts */
/* Controller UI state (ctrlui.c; docs/CONTROLLER-UI.md): whether the controller presentation is active and which glyph set to show.
 * Settings come from the host (settings_apply_enhancements); input is tracked by padui. Nothing is drawn from this yet. */
enum { CTRLUI_OFF, CTRLUI_AUTO, CTRLUI_ON };                          /* controller_ui */
enum { CTRLUI_XBOX, CTRLUI_PLAYSTATION, CTRLUI_NINTENDO, CTRLUI_KEYBOARD };  /* glyph_style */
void ctrlui_configure(int mode, int glyph_setting);  /* mode CTRLUI_*; glyph_setting 0 = auto, 1..4 = style + 1 (button_glyphs) */
void ctrlui_set_pad_type(int style);                 /* host: the pad that sends buttons looks like this (CTRLUI_XBOX..NINTENDO) */
void ctrlui_input(int src);                          /* padui: a button/stick/key press from KEYS_* (KEYS_SOURCES = the stick) */
int ctrlui_by_pointer(void);                         /* 1 = the last input was the mouse or a finger (also before the first one) */
void ctrlui_input_pointer(void);                     /* padui: mouse or touch used */
int rt_cmd_layout(void);                            /* step 4a: the main-menu single-window layout is applied this frame (enhance.c) */
int rt_save_compact(void);                         /* step 6c: the compact save list is applied (latched at the save scene's widget build) */
void ctrlui_window_fill(int cui, int h, uint32_t *out, int n);  /* the colours of a window h high, from its top down (softface.h) */
void ctrlui_window_color(int rgb15);                /* #11: the controller look's window colour, r << 10 | g << 5 | b (0..31) */
int ctrlui_active(void);                             /* 1 = controller presentation now */
void ctrlui_hide_pad(int on);                       /* the field slide pad not drawn: from a two-finger cancel to the next press (touchq.c) */
int ctrlui_pad_hidden(void);
void ctrlui_host_pad(int on);                       /* Android's on-screen gamepad, or a page of the settings, is over the game: the field's Menu / Save buttons are not drawn */
int ctrlui_host_pad_on(void);
void ctrlui_battle_all(int on);                     /* Android, Buttons in battle = All: every battle in the controller look */
int ctrlui_battle_all_on(void);
void ctrlui_in_battle(int on);                      /* padui, each tick: the battle scene is up */
int ctrlui_live_active(void);                        /* the last input's look, without the screen hold (the F1 menu's layout only) */
void ctrlui_hold(int on);                            /* padui: 0 follow the input, 1 keep the look (a pad press may still switch to controller), 2 keep it both ways */
void ctrlui_battle_relayout(void);                   /* Fable 2.4: rebuild the docked battle lists after a resize (ctrlui_hooks.c) */
float rt_battle_tap_y(float y);                    /* controller UI: a battle tap mapped to the unshifted battlefield (ctrlui_hooks.c) */
int ctrlui_glyph_style(void);                        /* CTRLUI_XBOX..KEYBOARD */
int ctrlui_pad_style(void);                          /* the same for a pad in use, whatever the last key was */
extern void (*padui_touch)(int action, float x, float y);  /* host's touch entry (game_touch) */
extern void (*padui_modal)(int b);  /* set while a host box (name entry keyboard) takes every button pulse */
extern void (*g_hook_mark)(const char *tag);
extern int g_map_loads;                      /* hooks.c: LoadMap calls so far */
extern int g_player_pos[3];                   /* hooks.c: controlled character's layer, x, y (field; -1 = unknown) */
/* Prompt bar (padui.c): the buttons that do something on the screen up now; label = system_message section 0 id (0 = glyph alone). */
typedef struct { int button, sysmsg, flags; const char *text; } padui_prompt_t;  /* text: a ready label (a list row), used when sysmsg is 0 */
enum { PP_ON = 1, PP_PLUS_R = 2, PP_PLUS_X = 4 };  /* PLUS_R / PLUS_X: a second glyph (R / X) after the first, one label for the pair */
int padui_prompts(padui_prompt_t *out, int max);         /* returns the count (0 = no bar); max >= 6 */
int padui_help_focus(void);                              /* Help list in controller mode: 0 = game row has the focus, 1 = the host "Controls" row has it, -1 = not on the Help list (or a host box is up) */
int padui_touch_battle(void);               /* padui.c, what Android's overlay leaves out: 0 nothing, 1 the title in the touch look (A/B/X/Y), 2 a battle in the
                                             * touch look (#14; owner 12-24: also Sprint, START, R), 3 the same with a list open that lies under the stick */
int padui_menu_row(void);                   /* "Buttons in menus": what Android's overlay does with A / B / X / Y on a menu page (padui.c g_menu_row); any thread */
enum { PADUI_ROW_HIDE = 1 << 20 };
int padui_prompt_item_rule(padui_prompt_t *p, int n, int max);  /* the Item page's "A Use  X Discard" over padui_prompts' entries; returns the count */
void ctrlui_menus_all(int on);              /* Settings > Controls > Buttons in menus = All (ctrlui.c) */
int ctrlui_menus_all_on(void);
void ctrlui_host_row(float left);           /* the left edge of Android's row of on-screen buttons under a menu page, 0..1 of the window's width; 0 = none: the prompt line ends before it */
float ctrlui_host_row_left(void);
int padui_idle_button(int pb);              /* the PB_* button does nothing on the page up now (X in the controller look's main menu); any thread */
int padui_game_button_over(const float b[4]);  /* .. a box (left, top, right, bottom) lies on one of them */
int padui_game_button_at(float x, float y); /* a battle or the name entry page in the touch look: one of the game's own buttons (Back / the name, the target list's small ones; Reset, Accept, the name line) is at x, y (0..1
                                             * of the surface); any thread */
const char *padui_controls_word(void);       /* padui.c: the host Controls pill word (v0.1.5) */
int padui_equip_glyphs(float r[2][3], int *cur);  /* padui.c: LB / RB at the ends of the world-map viewer's tab window */
int ctrlui_eq_left(void);  /* ctrlui_hooks.c: the battle equipment change's header in the band: left, width, middle y */
int ctrlui_eq_width(void);
float ctrlui_eq_mid_y(void);
float ctrlui_eq_label_left(int h);
int padui_list_row(uint64_t list);  /* padui.c: the row of a game list the hand is on, -1 = none */
float ctrlui_eq_row_w(int remove);  /* ctrlui_hooks.c: the drawn width of the pointed item's name / of "Remove" */
int padui_equip_use(float r[4]);  /* padui.c: issue #24, "A Use" there (x, middle y, height in window pixels); 0 = no */
int padui_rowless_list(void);  /* padui.c: B69, lists without row frames in the controller look (chapter prompt) */
int padui_help_host(void);                               /* 1 while the host Controls pill has the focus (also while its page is open) */
extern void (*padui_controls_open)(void);                /* set by the host (controls_page.c): opens the Controls page (it installs padui_modal) */
int padui_item_mode(void);                               /* step 4b: Item page mode for the host tag (0 Use, 1 Organize, 2 Discard), -1 = no tag */
int padui_worldmap_on(void);
int padui_take_beasts(void);                            /* 1 = the main menu's row "Bestiary" was chosen (once; host/settings_beasts.inc) */
void padui_ask_beasts(void);
int padui_take_map(void);                               /* 1 = R was pressed on the field where the game has no map of its own (once; host/settings_map.inc) */
void padui_ask_map(void);                              /* the same wish from the touch look's own button (host/mapbtn.c) */
int ctrlui_field_menu(void);                          /* 1 = the game's Menu button is there now */
int ctrlui_field_menu_box(float r[4]);                 /* the same, and where it is */
void ctrlui_own_map(int on);                          /* the player's Map button stands elsewhere or has another size (host/mapbtn.c): the game's own is not drawn */
int ctrlui_own_map_on(void);
int padui_game_map_at(float x, float y);               /* 1 = a point of the window is on the game's own Map button */
int padui_tap_game_map(void);                          /* taps it */
int padui_game_menu_at(float box[4]);                   /* the game's Menu button in the window: left, top, right, bottom; 0 = not there */
int padui_game_map(void);                              /* 1 = the game shows its own Map button now (the world map viewer) */
uint32_t wm_edge_col(void);  /* padui.c: the viewer's margin colour */
int padui_config_page(void);
int padui_pick_widget(void);  /* padui.c: B69, the field target pick widget is being drawn */  /* padui.c: B69, the config page (controller look) */
int padui_target_side_dir(void);  /* padui.c: target select, -1 Left / 1 Right switches sides now, 0 none */
int padui_worldmap_tab_dim(uint64_t item);  /* padui.c: B69, the world-map viewer's other tab (grey label) */
int ctrlui_wm_rect(int *L, int *W);  /* ctrlui_hooks.c: B69, the world-map panel windows */  /* padui.c: the world-map viewer is up (controller look) */
int padui_worldmap_back(uint64_t item);                 /* controller UI step 6g: the world-map viewer's Back button (JobsMenuButton) */
int padui_config_tab(uint64_t item);                      /* controller UI step 6h: config page tabs 1 2 3 (MenuWidget 0x18d..0x18f) */
void padui_config_row(void *ctx, uint64_t item);          /* padui.c: config option values laid out by label width (controller mode), pristine when off */
void padui_shop_page(void);                                /* padui.c: LB / RB in a shop's list: hands the game the row to go to */
int padui_shop_choice(void);                               /* padui.c: a shop's hand is on Buy / Sell, not in the list (controller look) */
int padui_shop_list(void);                                 /* padui.c: a shop's list has the hand: 1 buy, 2 sell, 0 = neither (controller look) */
void padui_shop_tabs(float db, float ds, int wb, int ws);   /* padui.c: the shop Buy / Sell labels moved by db / ds (label widths wb / ws): zones follow */
void padui_save_label_w(int id, int w);                    /* padui.c: measured Yes / No label width (save scene) */
void padui_name_label_w(int id, int w);                    /* padui.c: measured name-entry Reset / Accept label width */
int padui_side_badge(float r[4]);                          /* padui.c: battle target select side-switch pill (id -5 / -3) window rect for the d-pad badge, 0 = none */
int padui_target_hint(float *hx, float *hy, int *xl, int *sl);  /* padui.c: FF6PR target-select hint line (X All / Single, Left / Right side), 0 = none */
int ctrlui_target_hint_pos(float *gx, float *gy);             /* ctrlui_hooks.c: the target window's top-left (game units), 0 = not in the band layout */
int padui_target_badge(float r[4]);                        /* padui.c: battle target select "all" pill window rect for the X badge, 0 = none */
extern int (*padui_glyph_width)(int h, int style, int button);  /* padui.c: the host's ov_glyph_width (set by promptbar_draw; NULL in a host without the overlay) */
void padui_title_glyph_set(float x, float y, float w, float h);  /* padui.c: the title's PRESS (A) TO START glyph slot this frame (game coords) */
int padui_title_glyph(int win_w, int win_h, int r[4]);         /* padui.c: that slot in window pixels (once per frame), 0 = none */
int padui_save_msg(int y, int h, int *on);
int padui_save_msg_x(int x);
void padui_save_label_x(int id, int x);
void padui_save_label_ink(int id, float w);
void padui_dialog_lab(uint64_t item);  /* padui.c, owner finding 18: the popup dialog's Yes / No label draw (its JobsMenuButton, 0 = none) */
int padui_dialog_lab_on(void);   /* its id (1 / 2), 0 = none */
int padui_dialog_lab_x(void);    /* its centre, button-local */
void padui_button_draw(uint64_t item);  /* JobsMenuButton::Draw's button */
void padui_label_log(const char *text, int game_x);
int padui_title_lab_x(void);     /* a title menu row's centre, button-local; -1 = the button drawn is not one */
void padui_dialog_ink(float w);
int padui_dialog_btn(uint64_t item);
int padui_dialog_fit(void);
void padui_dialog_layout(int h, int tw, int lines, int titw, int win[4], int *msg_y, int *tit_y);
void padui_dialog_line(float w);
void padui_dialog_count(int on);
void padui_dialog_arrow(const int win[4], float *x, float *y);
/* shared centring (padui.c, owner findings 8 / 12): see the block comment there */
float padui_centre_v(float top, float bot, float ht, float hr, float gap, float *row_top);
void padui_centre_pair(float cx, float a, float b, float g, float *ca, float *cb);
float padui_centre_text(int on);                         /* padui.c: the save scene's confirm text y (finding 8: message + Yes / No centred) */
int padui_save_yn(int id);                                 /* padui.c: save-scene Yes / No drawn frameless (no pill, no icon) in controller mode */
int ctrlui_btl_hidden(uint64_t item);
int ctrlui_docked_cell(float w);
int ctrlui_band_list(uint64_t l);
void ctrlui_head_note(int cx, int tw, int left);
int ctrlui_head_hand_dx(int row, int col);                /* ctrlui_hooks.c: a list moved into the battle band (v0.1.5) */
int ctrlui_battlefield_up(void);  /* units the controller look draws the battlefield higher (20, Lower 4), 0 in the touch look */
int ctrlui_actor_head_top(int *top);  /* ctrlui_hooks.c: the acting member's sprite top relative to its anim point (turn marker) */  /* ctrlui_hooks.c: a battle list cell of a docked list (command / target): labels left-aligned after the hand */                     /* ctrlui_hooks.c: battle Back / group-swipe pill not drawn in controller mode (hit rect kept) */
extern uint64_t g_draw_widget;
int padui_frameless_button(uint64_t item);
int padui_frame_hidden(int id);                          /* walk W16: DrawWidget entries drawn without their DrawButton frame (name entry 0x162 / 0x163) */
int padui_name_auto(void);                              /* controller UI step 6i: 1 once per name entry (fake touch opens the text box) */
int padui_pill_hidden(int id);                           /* controller UI: is the MenuClass widget table entry `id` a pill to leave undrawn now? */
int padui_list_hand(uint64_t list, int *col, int *row);  /* controller UI step 3: JobsMenuListControl::Draw draws the game hand at the focused cell */
#ifndef FFD_V113  /* 1.1.3: cui_hook_t = g32 * */
void padui_hand_draw(ctx_t *c);                          /* controller UI step 3: end of MainDraw, the game hand at the focused item */
#endif
void padui_select_apply(uint64_t widget);               /* controller UI step 2d: writes the pending B result into the select-list widget (ctrlui_hooks.c) */
const char *padui_char_word(void);
const char *padui_target_word(int k);          /* the battle target line: 0 all, 1 single, 2 enemies, 3 allies */
int padui_title_pre(void *hook, int lay_id, int si, int xi, int yi, int ai);  /* padui.c finding 14: a sub-menu title draw (arg indices: str, x, y, anchor) */
void padui_title_post(void);
int padui_title_menu_box(int r[4]);  /* the title's own menu in window pixels, 0 = not open */
int padui_title_step(void);          /* TitleScene's step, 0..3 = start, touch, slide, menu; more: it fades, ends or shows something else; -1 = not the title */
float padui_title_fade(void);        /* 0..1: what we show on the title comes up with the game's own line there */
int padui_title_page(int r[4]);      /* the touch look's white title page in window pixels; returns where the game's own picture (its 384 units) ends in it */
int padui_title_box(int r[4]);   /* the title window in window pixels, 0 = none this frame */
int padui_title_fill(int x, int y, int w, int h);                      /* padui.c: "Character" (the LB / RB pair's word) in the game's language */
/* the naming scene for the page of the controller look (host/namepage.c): who, their default name ("" = none), the game's description */
typedef struct { int who; char def[64], text[600]; } padui_name_t;
int padui_name_mode(void);                               /* 1 = the scene is up */
int padui_name_soon(void);                               /* 1 = it is up and opens the text box by itself with its next tick (controller look) */
int padui_name_info(padui_name_t *o);                    /* 0 = it is not */
void padui_name_accept(void);                            /* the game's own Accept, as soon as it can be pressed */
int padui_magic_whom(uint64_t menu);                      /* 1 = the Magic page asks for the hero: state 2, and 3 = the one tick after a cast in which the game builds its list anew */
int padui_hero_tap(void);                                /* 1 = our own tap on a hero's row (Item) is under way: the game's list clicks for every tap */
void padui_sound(int se);                                /* the game's sound on its next tick: 1 cursor, 3 not possible */
const char *padui_sysmsg(int id);                        /* the game's own string in the running language, or NULL */
/* language packs (langpack.c, GitHub issue #3): Spanish = the engine in English with the English column of each text table replaced */
void langpack_set(int on);
int langpack_active(void);
uint8_t *langpack_patch(const uint8_t *t, size_t limit, int per, int nlang, int lang, size_t *out_len);
int padui_minimap_flip(void);                 /* the game's Config "Display minimap" the other way: 1 on, 0 off now; -1 this map has none (nothing changed), -2 no map is up */
int padui_minimap(void);                      /* the mini map: 2 on the screen's map, 1 this map has none, 0 off in the game's Config, -1 no map is up */
int padui_scene(void);                        /* GameClass+0x175f8: 1 title, 3 field, 4 battle; -1 before init */
int padui_title_menu(void);                   /* 1 = the title's menu is up (not "press start") */
void padui_title_run(int on);             /* the host, every frame: a Rift run is on (ctrlui_w.c: the logo leaves room for its sign) */
int padui_title_rifts(void);                  /* 1, once = its "Dimensional Rifts" was chosen (ctrlui_w.c) */
int padui_menu_page(void);                    /* #9: controller look on a menu / save page (not battle): the box moves down (wsaxis.h) */
int padui_menu_off_px(int win_w, int win_h);  /* #9: that move in window pixels (0 elsewhere) */
int padui_menu_off_touch(void);               /* #9: the move at the game's surface size (touchq: a touch moves back up by it) */
int padui_title_y(void);                       /* #16: the sub-page title window's y (-20, its top kept >= 4 units on screen) */
int padui_menu_off_u(void);                   /* #9: the same in game units, rounded up (the FillRect edge rule's extra top / bottom reach) */

/* argument helpers for import shims */
#define A(i) (c->x[i])
#define P(i) ((void *)(uintptr_t)c->x[i])
#define S(i) ((const char *)(uintptr_t)c->x[i])
#define RET(v) (c->x[0] = (uint64_t)(v))
#define FA(i) (c->v[i].f[0])
#define DA(i) (c->v[i].df[0])
#define RETF(v) WF32(c, 0, (v))
#define RETD(v) WF64(c, 0, (v))

/* guest variadic arguments: from registers (a variadic call) or from an AArch64 va_list */
typedef struct {
    ctx_t *c;
    int va;
    int gr, vr;           /* register mode: next x / v register */
    uint64_t stack;       /* next stack slot */
    uint64_t gr_top, vr_top;
    int gr_offs, vr_offs; /* va_list mode */
} gargs_t;
void gargs_regs(gargs_t *g, ctx_t *c, int first_gr, int first_vr);
void gargs_va(gargs_t *g, ctx_t *c, uint64_t va_list_ptr);
uint64_t gargs_int(gargs_t *g);
double gargs_double(gargs_t *g);
int gformat(char *out, size_t n, const char *fmt, gargs_t *g);

/* subsystems */
void jni_init(void);
uint64_t jni_env(void);
uint64_t jni_activity(void);
void gl_log_open(const char *path);
void gl_frame_end(void);

/* Opt-in deterministic mode for the reference diff runs (--fixed-clock / FFD_FIXED_CLOCK=1): the game's clock_gettime and
 * time() advance 1/60 s per render(); the host feeds exactly 800 audio frames per render(). Off = wall clock. */
extern int g_fixed_clock;
/* Enhancements (enhance.c; docs/NOTES.md "Fast-forward", "Widescreen") */
void rt_ff_set_speed(int k);        /* 2..4 */
void rt_ff_set_mode(int toggle);      /* owner 12-13: 0 hold (default), 1 toggle (ff.c) */
void rt_turnmark_preview(int v);    /* the settings' Preview pictures (savedpics.c): 0 side, 1 above for the next frames, -1 the setting again */
void rt_turnmark_set(int above);     /* owner 12-13 (BACKLOG #10): the battle turn marker above the head (enhance.c / enhance113.c) */
void rt_ff_press(int on);            /* a fast-forward input went down / up: holds, or flips in toggle mode */
int rt_ff_active(void);              /* fast-forward is on now */
void rt_ff_hold(int on);            /* the fast-forward key is held / released */
int rt_ff_factor(void);             /* current clock speed (1 = normal) */
int64_t rt_ff_offset_ns(void);      /* added to every clock the game reads */
void rt_ff_render_begin(void);      /* around each render(): play time stays real time */
void rt_ff_render_end(void);
void rt_widescreen_set(float aspect);  /* 0 off, -1 = the window's shape, else width / height */
void rt_enhance_frame_begin(void);     /* before each render() */
int rt_ws_dx(void);                    /* the margin on each side of the 640 box (0 = not wide) */
int rt_ws_full_dx(void);               /* the same to the picture's real edge (rt_ws_dx: a menu's margin, at most 16:9) */
int rt_msg_shown(void);                 /* a field message is on screen (enhance.c, enhance113.c) */
int rt_field_shown(void);  /* the field or the world map, no menu page, shop or save screen over it; 2 = a message is up (rewards.c, rewards113.c) */
int rt_msg_tight(void);                 /* a list is open above a Low message window: it has no room for the key hints (talkbox.h) */
float rt_msg_edges(int dw, int dh, float *right, float *bottom);  /* a bottom message's edges in window pixels (its unit in pixels, 0 = none) */
int rt_ui_pushed(void);                /* enhance.c: how much lower BattleDraw's window block is being drawn right now (order B; 0 = not in it) */
int rt_ws_dy(void);                    /* order B: the margin above / below the 384 box (0 = 5:3 and wider, or off) */
int rt_ws_capped(void);                /* owner 12-11: 1 = wider than 16:9, the UI sits in a centred 16:9 box (rt_ws_dx is its margin) */
int rt_ws_width(void);                 /* this frame's logical width (640 = 4:3 box) */
void audio_duck(int on);               /* imports_sl.c: fade the mixed output out (on) / back in */
/* Coverage builds (-DFFD_COVERAGE=ON; docs/COVERAGE.md): dump the counters to FFD_COV_OUT. No-ops otherwise. */
void rt_cov_init(void);
void rt_cov_dump(void);
void rt_fixed_clock_set_frame(uint64_t frame);
