/* Portraits from the player's art pack (owner's job for 0.9.3): the controller look's menu pages show a member's picture in place of the
 * small job figure (M, ctrlui_hooks.c); the dialogue window's faces build on the same two calls (B). The pictures are not ours and are in
 * no package: they come with the player's downloadable art pack, as its set "powerpanda", folder portraits/.
 *   portraits_dir()            the folder the pictures are read from, or NULL when there is none (the one place that knows where it is)
 *   portraits_file(name, ..)   any PNG of that folder as a GL texture, any size, kept once read; 0 = not there (or not a picture)
 *   portraits_tex(member)      member-NN.png (NN = the member's id, two digits), only when it is 160 x 160; 0 = the figure stays
 * Draw one with gl1_host_quad(tex, x, y, w, h, r, g, b, a) (gl1.h): any place and size in the units of the matrices set at that moment,
 * with a tint, in the game's own draw order. */
#ifndef FFD_PORTRAITS_H
#define FFD_PORTRAITS_H
#include <stdint.h>
const char *portraits_dir(void);
uint32_t portraits_file(const char *name, int *w, int *h);  /* w, h may be NULL */
uint32_t portraits_tex(int member);
/* the same picture with soft edges (softface.h); kept while s stays the same, made anew when it changes */
uint32_t portraits_file_soft(const char *name, const void *soft);  /* a soft_face_t */
/* THE SMALL ONES (owner 12-30): menu/member-NN.png in the same folder, PT_SMALL x PT_SMALL, only for the menus. The setting menu_portraits: */
enum { PT_SPRITES, PT_PIXEL, PT_HD };  /* the game's figures; the small ones; the large ones */
#define PT_SMALL 40
const uint8_t *portraits_small_px(int member);  /* RGBA, kept until portraits_forget, or NULL */
int portraits_small_there(void);                /* the pack has some */
void portraits_small_cut(const uint8_t *px, int n, int grey, uint8_t *out);  /* one of them n x n, RGBA: each pixel its exact share of the art under it (soft edges, unless n is a whole multiple) */
/* THE HD HEADS (owner 12-31): menu-hd/member-NN.png, a square from PT_HEAD_MIN on (PowerPanda's: 80 x 80), only for the menus; the 160 x 160 ones stay for the talks and the naming page.
 * A pack without them: the large ones in the menus too, as up to 0.9.7 */
#define PT_HEAD_MIN 48
#define PT_HEAD_MAX 240
const uint8_t *portraits_head_px(int member, int *n);  /* RGBA, n x n, kept until portraits_forget, or NULL */
int portraits_heads_there(void);
void portraits_head_cut(const uint8_t *px, int m, int n, int grey, uint8_t *out);  /* one of them (m x m) smooth at n x n */
int portraits_small_size(float px);             /* THE SIZE RULE: room for px pixels: the largest whole multiple of PT_SMALL in it, from twice up; less room: all of it */
uint32_t portraits_file_grey(const char *name, int *w, int *h);  /* the same picture without colour */
uint32_t portraits_tex_grey(int member);
/* where something is drawn in the picture, as shares of its width (0 .. 1): the see-through margins differ from face to face, so pictures are
 * lined up by these, not by their frames. 0 = no such picture */
int portraits_file_span(const char *name, float *left, float *right);
int portraits_span(int member, float *left, float *right);
void portraits_forget(void);  /* the folder or its files changed (an import, a set removed): everything is read again when next asked for */

/* THE LAYOUT'S NUMBERS, all in this one place (owner 12-26: "we'll start with D"; they may still change). In window pixels at 1280 x 720, where
 * one unit of the game's 640 x 384 menu is 1.875 px; portraits_units(what) gives game units. Each has a test value of the same name with
 * FFD_PORTRAITS_ before it (FFD_PORTRAITS_ROW_BACK=30 ...), for comparison pictures. */
/* THE MEMBER ROW'S TEXT, each layout record at its place (ORCH's drawing A, 12-26): game units as layout.dat has them; a number's x is its right edge.
 * From the drawing's pixels at 1280 x 720: a right edge = (x + 21.7) * 1.875, a text's left edge = (x + 25) * 1.875, a line's middle = (y + 25.07) * 1.875
 * below the row's top line (measured). Line 1: name, LV, job. Line 2: HP, JLV. Line 3: MP, AP. */
#define PT_ROW_RECS(X) \
    X(0x01, 145, 8)  /* name, left edge 318 px */ \
    X(0x03, 241, 8)  /* "LV", 500 px */ \
    X(0x04, 283, 8)  /* level, right edge 572 px */ \
    X(0x02, 317, 8)  /* job, 640 px */ \
    X(0x05, 145, 27) X(0x06, 213, 27) X(0x07, 216, 27) X(0x08, 283, 27)  /* "HP" 318 px, current R 440, "/" middle 456, most R 572 */ \
    X(0x0d, 317, 27) X(0x0e, 395, 27) X(0x0f, 399, 27) X(0x10, 437, 27) X(0x11, 437, 27)  /* "JLV" 640 px, current, "/", most R 860; "Master" R 860 */ \
    X(0x09, 145, 46) X(0x0a, 213, 46) X(0x0b, 216, 46) X(0x0c, 283, 46)  /* "MP" as HP */ \
    X(0x12, 317, 46) X(0x13, 395, 46) X(0x14, 399, 46) X(0x15, 437, 46)  /* "AP" as JLV */
/* THE STATUS PAGE'S TEXT (ORCH's drawing B, 12-26), each record at its place, game units; a number's x is its right edge. From the drawing's pixels at
 * 1280 x 720 on this page: x = px / 1.875 - 21.3, y = (the line's middle) / 1.875 - 24 (measured). */
/* ONE HERO'S TOP, THE SAME ON EVERY PAGE (owner 12-26, "one size"): Status (both views), Job, Ability, Equipment, Magic. The face is PT_HERO_FACE_PX high, its
 * DRAWN left edge at PT_HERO_LEFT_PX, in the middle of its window; the name starts at PT_HERO_NAME_PX. Without a face the middle of the game's figure (51 x 86 px,
 * its own size) stands at PT_HERO_FIG_PX, in the middle of the window too. PT_HN is the name's x in a page's record units (px / 1.875 - 21.3): what stands beside
 * the face is written from it. The main menu's rows and the heroes a spell can go to are lists: their faces have sizes of their own */
#define PT_HERO_FACE_PX 150.0f
#define PT_HERO_LEFT_PX 70.0f
#define PT_HERO_FIG_PX 145.0f
#define PT_HERO_NAME_PX 260
#define PT_HN 117
#define PT_MID_TOP_PX 105.0f     /* the middle of the top window: Job, Ability, Magic (20 .. 190 px); Status, one big window, has its hero on the same place */
#define PT_MID_EQ_PX 145.0f      /* .. Equipment (20 .. 270 px) */
#define PT_STATUS_BOX {0, -5, 640, 341}  /* record 0xd0, the Status page's window: 20 .. 660 px */
/* THE TEXT IN THE BOTTOM WINDOW (owner 12-26: "yes"), the same on Job, Ability, Equipment and Magic: line 1, 2, 3 at 572, 602, 632 px, one size (the game's 14;
 * it draws the Job page's and what a kind of magic is with 16). The y of a DrawString: line i at PT_LOW_Y + PT_LOW_STEP i (cui: portraits_low_*) */
#define PT_LOW_Y 282
#define PT_LOW_STEP 16
#define PT_LOW_Y3 314
#define PT_LOW_BIG 0.875f        /* 14 of 16 */
#define PT_ST_HERO_R 384                 /* the hero's values: right edge 760 px, the stats' second column's */
#define PT_ST_HERO_X1 760                /* .. and their dotted lines' end */
#define PT_STATUS_RECS(X) \
    X(0xd3, PT_HN, 7)  /* name 260 px, on the line at 58, as on the other pages; the hero's rows below it stand on the right block's lines, their values R 760 */ \
    X(0xdd, PT_ST_HERO_R, 34)  /* job, right-aligned (portraits_row_text), after the word "Job" (statuspage.c) */ \
    X(0xd5, PT_HN, 56) X(0xd6, PT_ST_HERO_R, 56)  /* "LV", level */ \
    X(0xe9, PT_HN, 78) X(0xea, PT_ST_HERO_R - 48, 78) X(0xeb, PT_ST_HERO_R - 40, 78) X(0xec, PT_ST_HERO_R, 78)  /* HP: label, current, "/", most: as far apart as JLV's and AP's */ \
    X(0xed, PT_HN, 101) X(0xee, PT_ST_HERO_R - 48, 101) X(0xef, PT_ST_HERO_R - 40, 101) X(0xf0, PT_ST_HERO_R, 101)  /* MP */ \
    X(0xd7, 416, 34) X(0xd8, 619, 34)  /* the right block, 820 px to R 1200, lines 108 + 42 i: EXP */ \
    X(0xd9, 416, 56) X(0xda, 619, 56)  /* TNL */ \
    X(0xdb, 416, 78) X(0xdc, 619, 78)  /* JP */ \
    X(0xde, 416, 101) X(0xdf, 571, 101) X(0xe0, 579, 101) X(0xe1, 619, 101) X(0xe2, 619, 101)  /* JLV: label, current R, "/", most R; or the one word */ \
    X(0x107, 619, 101)  /* "Mastered!" in place of the JLV numbers */ \
    X(0xe3, 416, 123) X(0xe4, 571, 123) X(0xe5, 579, 123) X(0xe6, 619, 123)  /* AP */ \
    X(0xe7, PT_HN, 123) X(0xe8, PT_ST_HERO_R, 123)  /* the job's "Stats +n %" */ \
    X(0x105, 27, 306) X(0x106, 133, 306)  /* "Equip OK" at the bottom, on the stats' edge (owner's ORCH 12-26), and its icons */ \
    X(0xf1, 27, 157) X(0xf2, 187, 157) X(0xf3, 27, 184) X(0xf4, 187, 184) X(0xf5, 27, 211) X(0xf6, 187, 211) X(0xf7, 27, 237) X(0xf8, 187, 237) X(0xf9, 27, 264) X(0xfa, 187, 264)  /* STR SPD VIT INT MND: 90 px to R 390, lines 340 + 50 i */ \
    X(0xfb, 224, 157) X(0xfc, 384, 157) X(0xfd, 224, 184) X(0xfe, 384, 184) X(0xff, 224, 211) X(0x100, 384, 211) X(0x101, 224, 237) X(0x102, 384, 237) X(0x103, 224, 264) X(0x104, 384, 264)  /* ATK ACC EVA DEF RES: 460 px to R 760 */
#define PT_STATUS_NAME_PX 30.0f
#define PT_STATUS_JOB_PX 28.0f

/* the thin line between two rows: from 62 px to 868 px, 2 px high, on the row's top line; not above the first row */
#define PT_ROW_LINE_RGB 110, 132, 215

#define PT_LAYOUT(X) \
    X(ROW_FACE, 118)      /* a member row's face: its height (the picture is square) */ \
    X(ROW_BACKFACE, 118)  /* .. of a member in the back row (the same; smaller was options A and B) */ \
    X(ROW_LEFT, 45)       /* the front row's faces: their DRAWN left edge (not the picture's frame) from the row's left; the hand's strip lies before it */ \
    X(ROW_BACK, 60)       /* the back row's faces stand this far further right */ \
    X(SAVE_BACK, 30)      /* .. on the page that asks before a save is loaded or written over (portraits_save_rows): its rows are narrower */ \
    X(ROW_TEXT, 0)        /* (way D's shift of names and levels; 0 since every record has its own place, PT_ROW_RECS) */ \
    X(ROW_LINE_X0, 16.9)  /* the thin line between rows: from here .. */ \
    X(ROW_LINE_X1, 822.9) /* .. to here, from the row's left (62 px and 868 px of the window) */ \
    X(ROW_LINE_H, 2)      /* its height */ \
    X(ROW_AIL_X, 546.9)   /* the one ailment sign shown (28 px): its left edge, x 594 px of the window, in the room 584 .. 632 right of the level (a sign at x lands at (x + 25.07) * 1.875) */ \
    X(ROW_AIL_Y, 17.1)    /* .. and its top, 48 px below the row's top line: centred on line 1 (a sign at y lands at (y + 19.5) * 1.875) */
enum {
#define X(n, v) PT_##n,
    PT_LAYOUT(X)
#undef X
    PT_LAYOUT_N
};
/* the rows' text: the game's menu font is 26 px high at 1280 x 720; the name a little bigger, the labels (LV, HP, MP, JLV, AP) a touch smaller and light blue */
#define PT_FONT_PX 26.0f
#define PT_ROW_NAME_PX 28.0f
#define PT_ROW_LABEL_PX 24.0f
#define PT_ROW_NAME_ROOM_PX 170.0f  /* the name's room: from its left edge (318 px) to 488 px, before "LV"; a longer name is drawn smaller, never cut */
#define PT_ROW_LV_WIDE_PX 44.0f   /* a level label drawn wider than this (French "Niv.") .. */
#define PT_ROW_LV_WIDE_DX_PX 6.0f  /* .. starts this far further left (x 494; a name ends at 488), so the level after it keeps its air; ORCH 12-26 */
#define PT_LABEL_RGB 165, 205, 250
float portraits_units(int what);
int portraits_rows_on(void);       /* the menu pages are laid out by the numbers below: in the whole controller look, with portraits or without (owner 12-26: "i like those screens") */
/* the member's portrait for a menu page (grey: a member who is knocked out), or 0: menu_portraits is off, or there is no picture of this member: the
 * game's figure stands in the face's place then */
uint32_t portraits_menu_tex(int member, int grey);
int portraits_save_rows(void);     /* the rows drawn now are those of the page that asks before a save is loaded or written over: the game's own places, but name and level PT_SAVE_TEXT further right, clear of a back row's face */
#define PT_SAVE_TEXT 11            /* (game units: 20 px; the name keeps 168 px up to the job) */
#define PT_SAVE_NAME_ROOM_PX 164.0f
int portraits_rows_text_dx(void);  /* PT_ROW_TEXT in whole game units while portraits_rows_on(), else 0 (cmdlay.c moves the records) */
/* a member row's layout record (ids 1 .. 0x15: name, job, "LV", level, HP / MP / JLV / AP labels and numbers) at a place of the layout's own: 1 = *x, *y
 * (game units, as layout.dat has them; a right-anchored record's x is its right edge) are to be used while portraits_rows_on() */
int portraits_row_rec(int id, int *x, int *y);
/* right before a member row's record `id` draws its string (both engines' DrawLayoutData string sites): the name's size, a label's size and colour
 * are set for that one string (gl1_text_fit / gl1_text_tint); 1 = set: the caller turns the fit off after the call, as for a fitted label */
int portraits_row_text(int id, int w, int *dx);  /* w: the string's width in game units at the font's own size for the name (id 1: made smaller to end before "LV") and the "LV" label (id 3: a wide one, French "Niv.", starts *dx further left), else 0 */
/* at DrawLayoutData's entry (both engines): what to add to the call's dx / dy so that record `id` lands at its place of a page laid out around the
 * portraits (the status page so far); 1 = something to add */
void portraits_status_digits(int w);  /* statuspage.c, before the page's records: how wide four digits are now */
int portraits_layout_delta(int id, int *ddx, int *ddy);  /* *ddy comes in with the dy of the call */
/* THE PAGE BESIDE STATUS (the owner's "Version A" 12-28; statuspage.c): the slots stand where Status has EXP .. AP, drawn by the game from its own records;
 * the rest is drawn by statuspage.c. The game takes the places of what it draws there itself from the records 0x115 and 0x116, so these are changed in the
 * table while the page shows (cmdlay.c). */
#define PT_ST2_OFF -2000        /* the game's windows of that page (records 0x115, 0x116) and what it draws from their places: off the screen (their y) */
#define PT_ST2_SLOT_X 416       /* a slot's label (0x10f .. 0x113), 820 px, on the lines of EXP .. AP */
#define PT_ST2_ITEM_X 470       /* .. its item (0x114): the icon 920 px, the name 964 px */
#define PT_ST2_SLOT_DY 26.0f    /* .. their lines' middle: y = px / 1.875 - this */
#define PT_ST2_ITEM_DY 24.0f
#define PT_ST2_ITEM_ROOM 125       /* .. the name's room up to the end of its line, 1199 px; .. and up to 1228 px */
#define PT_ST2_ITEM_ROOM_OWN 141
#define PT_ST2_ICON_X 920
#define PT_ST2_LABEL_ROOM 47    /* a label's room up to the icon; longer: smaller */
int portraits_rec_box(int id, const int own[4], int want[4]);  /* cmdlay.c: 1 = record `id` (own x, y, w, h) has the place want[] now */
int portraits_fill_inside(int x, int y, int w, int h);  /* 1 = this fill is a window's of a page laid out around the faces that reaches above the page's top: no edge fill (cmdlay_pick_fill) */

/* THE JOB PAGE (ORCH's drawing, 12-26), window pixels at 1280 x 720. On this page a text's x = px / 1.875 - 21.3, a line's middle y = py / 1.875 - 25,
 * a window's top y = py / 1.875 - 15.6 (measured). The top window: the face, the name and job, JLV, AP and JP. */
#define PT_JOB_TOP_BOX {0, -5, 640, 91}   /* record 0x41, the top window: 40 .. 1238 px, 20 .. 190 px (game units x, y, w, h) */
/* .. the hero on the left (name, LV, JP: the numbers end on one edge), the job they have now on the right (name, "Mastered!" or JLV behind it, "Equip OK"
 * and its icons, AP); owner 12-26, after Final Fantasy V's page. JLV's column stands behind the longest job name of all languages (Spanish "Mago supremo").
 * The icons: Jobless has 21, 620 px: they start at PT_JOB_ICON_X, or behind a longer label (French), and end inside the window either way. */
#define PT_JOB_X2 (PT_HN + 101)      /* the right column: 450 px, as on the other pages */
#define PT_JOB_X3 (PT_HN + 219)      /* "Mastered!" / JLV: 670 px */
#define PT_JOB_ICON_X (PT_HN + 174)  /* 585 px */
#define PT_JOB_ICON_GAP 6            /* .. at least this far behind the label */
#define PT_JOB_RECS(X) \
    X(0x48, PT_HN, 6) X(0x49, PT_JOB_X2, 6)  /* name (30), job (28), on the line at 58 */ \
    X(0x19, PT_HN, 31) X(0x1a, PT_HN + 50, 31)  /* LV (records of DrawMemberInfoSub, drawn by abilpage_job_level): number R 353 px, line 105 */ \
    X(0x4c, PT_HN, 54) X(0x4d, PT_HN + 50, 54)  /* JP, line 148 */ \
    X(0x4f, PT_JOB_X3, 6) X(0x50, PT_JOB_X3 + 49, 6) X(0x51, PT_JOB_X3 + 61, 6) X(0x52, PT_JOB_X3 + 101, 6)  /* JLV: label, current R, "/", most R */ \
    X(0x53, PT_JOB_X3, 6)  /* "Mastered!" in place of JLV and AP (the record is centred: portraits_row_text) */ \
    X(0x4e, PT_JOB_X2, 31) X(0x59, PT_JOB_ICON_X, 31)  /* "Equip OK" and its icons */ \
    X(0x54, PT_JOB_X2, 54) X(0x55, PT_JOB_X2 + 67, 54) X(0x56, PT_JOB_X2 + 79, 54) X(0x57, PT_JOB_X2 + 119, 54)  /* AP: label, current R, "/", most R */
/* .. the grid of jobs in the middle window: PT_JOB_PER a row, a figure's middle at PT_JOB_X0 + PT_JOB_STEP i, the second row half a step further
 * right; the rows' middles PT_JOB_Y0 / _Y1; the level n / max centred PT_JOB_LV_DY under a figure's middle (all px). The game draws a cell's figure,
 * level and hand from the cell's place (cell + (30, 28) the figure); the level sits right of the figure there: moved by PT_JOB_LV_*. */
#define PT_JOB_PER 7
#define PT_JOB_X0 130
#define PT_JOB_STEP 165
#define PT_JOB_Y0 262
#define PT_JOB_Y1 408
#define PT_JOB_LV_DY 62
#define PT_JOB_HAND_DX -67       /* the hand's left edge from the figure's middle: clear of the figure */
#define PT_JOB_FIG_DX 16         /* without a face: the figure's record 0x58, to PT_HERO_FIG_PX, PT_MID_TOP_PX (game units, measured) */
#define PT_JOB_FIG_DY -17
#define PT_JOB_LV_UNITS 33       /* the level's line, from the figure's anchor line to PT_JOB_LV_DY under its middle (game units, measured) */
#define PT_JOB_HAND_UNITS -14    /* the hand, from the game's place in a cell (game units, measured) */
#define PT_JOB_MID_BOX {0, 88, 640, 163}   /* record 0x44, the grid's window: 194 .. 500 px (game units) */
#define PT_JOB_LOW_BOX {0, 253, 640, 83}   /* record 0x42, the picked job's window: 504 .. 660 px */
#define PT_JOB_POP_DY -72                  /* the popup (window 0x43, choices 0x45 / 0x46): into the grid's window */
#define PT_JOB_POP_DH 4                    /* .. and a little higher than the game's, so that the levels of the two jobs behind it do not look out below it */
#define PT_JOB_LOW_RECS(X) \
    X(0x5b, 19, 262)  /* the job under the hand: its name, 75 px, line 536 */ \
    X(0x5d, 119, 262) X(0x5f, 183, 262)  /* JLV: label 263 px, at the icons' left edge; value R 383 */ \
    X(0x63, 119, 262)  /* "Mastered!" in place of JLV and AP */ \
    X(0x5e, 220, 262) X(0x60, 274, 262) X(0x61, 286, 262) X(0x62, 316, 262)  /* AP: label 452 px, current, "/", most R 632 */ \
    X(0x5c, 19, 274)  /* the description (its lines: PT_LOW_Y) */ \
    X(0x5a, 19, 313) X(0x64, 119, 313)  /* "Equip OK" and its icons, line 632 */
/* .. A on a job: the page that compares the two (the owner's yes to the drawing, 12-26). The top and the bottom window stay as they are, only the middle one
 * changes: the job they have now on the left, the picked one on the right, the seven values between them; Left / Right: the picked job's abilities. What the
 * other two windows say already (JLV, "Mastered!") is left out: PT_CMP_OFF. A value's row: its label's place in the table (PT_CMP_Y0 + PT_CMP_DY i). */
#define PT_CMP_OFF 3000
/* the scroll arrows of every list (owner 12-26; ctrlui_hooks.c list_arrow, ctrlui_w.c 0x4062a8) */
#define SCROLL_X 596             /* a page as wide as the window: DrawLayoutCursor's x */
#define SCROLL_DOWN 7            /* the down arrow above a list record's end */
#define SCROLL_GAP 3.2f          /* between an arrow and the frame: 6 px */
#define PT_CMP_Y0 100            /* the first of the seven rows, 20 (the game's step) apart: the fourth on the window's middle, 347 px */
#define PT_CMP_ARROW_X 390       /* the change's arrow, its middle: 771 px (the table's x of record 0x75) */
#define PT_CMP_STEP 0.9f         /* the abilities' rows: 28.8 apart (the game: 32, five of them are higher than the window) */
#define PT_CMP_VIEW_Y 99         /* .. their view (SetScissor, a window's units): five rows, clear of the small arrows above and below */
#define PT_CMP_VIEW_H 144
#define PT_CMP_UP_Y 92           /* .. those arrows (DrawLayoutCursor) */
#define PT_CMP_DOWN_Y 236
#define PT_CMP_NAME_ROOM 150     /* an ability's name ends before its points: a longer one is drawn narrower */
#define PT_CMP_RECS(X) \
    X(0x65, 112, 186) X(0x69, 537, 186)  /* the jobs' names, their middles 250, 1046 px, line 396 */ \
    X(0x77, 112, 155) X(0x78, 531, 155)  /* their figures above the names */ \
    X(0x66, 0, PT_CMP_OFF) X(0x67, 0, PT_CMP_OFF) X(0x68, 0, PT_CMP_OFF) X(0x6a, 0, PT_CMP_OFF) X(0x6b, 0, PT_CMP_OFF) X(0x6c, 0, PT_CMP_OFF) \
    X(0x74, 374, 0) X(0x76, 444, 0)  /* a value now R 742 px, and then R 872 (the row's y comes with the call) */ \
    X(0x7c, PT_HN, 105) X(0x7d, 166, 105) X(0x7e, PT_JOB_X2, 105)  /* an ability: "JLV", its number R 350 px, the name */ \
    X(0x7f, 401, 105) X(0x80, 410, 105) X(0x81, 444, 105) X(0x82, 444, 105)  /* its points, or "Mastered!" R 872 px */
int portraits_job_cell(int i, int *cx, int *cy);  /* 1 = job i of the list has its cell (the game's x, y of a cell) at *cx, *cy */
int portraits_job_move(int i, int n, int down);   /* the job Up / Down leads to from i, of n */
void portraits_job_zone(int i, int own[4], int r[4]);  /* the touch cell of job i: the game's own, and the one wanted now */
#define PT_PAGE_TAB_BOX {524, -5, 116, 29}  /* the page's name (Job, Ability, Equipment): a tab, wider for a longer name, in the top window's right corner (owner 12-26) */
/* THE ABILITY PAGE (ORCH's drawing, 12-26; abilpage.c): the top as on the Job page. DrawMemberInfoSub draws the records 0x17 .. 0x22 with its own + 30, + 24:
 * x = px / 1.875 - 51.3 (a right edge: - 49), a line's middle y = py / 1.875 - 48 */
#define PT_AB_RECS(X) \
    X(0x17, PT_HN - 30, -17) X(0x18, PT_HN + 71, -17)  /* name 260 px (30), job 450 px (28), on the line at 58 */ \
    X(0x19, PT_HN - 30, 8) X(0x1a, PT_HN + 20, 8)  /* "LV" 260 px, level R 350, line 105 */ \
    X(0x1b, PT_HN + 71, 8) X(0x1c, PT_HN + 143, 8) X(0x1d, PT_HN + 148, 8) X(0x1e, PT_HN + 212, 8)  /* HP: label 450 px, current R 580, "/" 598, most R 710 */ \
    X(0x1f, PT_HN + 71, 31) X(0x20, PT_HN + 143, 31) X(0x21, PT_HN + 148, 31) X(0x22, PT_HN + 212, 31)  /* MP, line 148 */
#define PT_AB_LEFT_BOX {0, 88, 203, 185}   /* 40 .. 420 px, 194 .. 540 px: the job's abilities and the player's slots */
#define PT_AB_LIST_BOX {205, 88, 435, 185} /* record 0x87: 424 .. 1238 px */
#define PT_AB_LOW_BOX {0, 275, 640, 61}    /* record 0x88: 40 .. 1238 px, 544 .. 660 px */
#define PT_AB_LINES 7            /* lines of the list in view: rows_g's pitch follows: (185 - 4) / (5 + 2) = 25 units */
#define PT_AB_ROWS_G 2
#define PT_AB_VIEW_Y 93          /* the list's view: its 7 x 25 in the middle of its window; the first line's middle at 228 px */
#define PT_AB_ROW0 105.0f        /* .. the first row's middle in the left window, on the same line */
#define PT_AB_STEP 25.0f
#define PT_AB_LEFT_ROOM 175.0f   /* the height all the rows on the left share */
#define PT_AB_LEFT_W 203
#define PT_AB_LEFT_X 38          /* an ability's sign at 111 px, its name 24 units further right */
#define PT_AB_LEFT_NAME 136      /* a name's room there; longer: smaller */
#define PT_AB_COL_X {235, 432}   /* the list's two columns: the signs at 480 px and 850 px */
#define PT_AB_NAME 144
#define PT_AB_CELL_LEFT 28       /* a touch cell: from this far left of the sign (the hand's strip) */
#define PT_AB_CELL_W 197         /* the columns' step (the second one ends before the strip at the right edge that scrolls when it is dragged) */
#define PT_AB_HAND_DX 31         /* the hand, left of the sign */
#define PT_AB_LINE_X0 62         /* the thin line between the two kinds of rows, px */
#define PT_AB_LINE_X1 398
#define PT_AB_HOST_X -24.0f      /* a host picture's 0, 0 against the window's pixel 0, 0 on this page, as on the Job page */
#define PT_AB_HOST_Y -15.8f
#define PT_AB_FACE_X -21.33f     /* .. as measured for the faces (a line's end does not need it as exactly) */
#define PT_AB_FACE_Y -16.33f
#define PT_AB_LOW_X 19           /* 75 px */
#define PT_AB_NEED_GAP 10
#define PT_AB_AIL_X (PT_HN + 53.0f)       /* the one ailment sign shown: right of the level, on its line */
#define PT_AB_AIL_Y 33.0f
/* THE MAGIC PAGE (ORCH's drawing, 12-26; magicpage.c): the windows, the lines and the bottom's places are the Ability page's */
#define PT_MG_COL3_X {234, 369, 504}  /* three spells a line: the signs at 479, 732, 985 px (two a line: PT_AB_COL_X) */
#define PT_MG_NAME_DX 24         /* a spell's name, right of its sign */
#define PT_MG_NAME3 84           /* .. its room there; longer: smaller */
#define PT_MG_NAME3_LAST 96
#define PT_MG_CELL3_W 135
#define PT_MG_KIND_X 38          /* a kind of magic: 111 px, on the line of the Ability page's signs */
#define PT_MG_KIND_ROOM 121      /* .. its room, up to the list's arrows */
#define PT_MG_PALE 0x60          /* the hand that waits */
#define PT_MG_COST_X 58          /* the cost: right edge 150 px */
#define PT_MG_INFO_X 117         /* the kind and level (the spell's name before them in the last step): 260 px */
#define PT_MG_INFO_GAP 24
#define PT_MG_FUSION_DX 60       /* what a fusion is made of: this far right of the game's places */
/* .. the heroes a spell can be cast on: five rows in the right window (the rows' own units: x 0 at PT_MG_ROW_X, 36 high) */
#define PT_MG_ROW_X 207
#define PT_MG_ROW_H 36
#define PT_MG_GAME_ROW_H 50      /* the game's */
#define PT_MG_ROWS_Y 2           /* the first row, from the window's top */
#define PT_MG_RECS(X) \
    X(0x17, 80, 10) X(0x18, 80, -2000) X(0x19, 0, -2000) X(0x1a, 0, -2000)  /* name 577 px; the job and LV are not shown */ \
    X(0x1b, 166, 10) X(0x1c, 231, 10) X(0x1d, 235, 10) X(0x1e, 285, 10)  /* HP: label 739 px */ \
    X(0x1f, 303, 10) X(0x20, 354, 10) X(0x21, 358, 10) X(0x22, 398, 10)  /* MP: label 996 px */
#define PT_MG_NAME_ROOM 82
#define PT_MG_ROW_HAND 1         /* the hand, left of the face */
#define PT_MG_FACE_PX 60.0f
#define PT_MG_FACE_LEFT_PX 502.0f  /* the drawn left edge */
#define PT_MG_FIG_SCALE 0.7f     /* .. without a face: the game's figure, smaller (it is higher than a row), its middle in the face's place: its record moves by */
#define PT_MG_FIG_DY -6
/* .. the heroes an item can be used on (menu page 3): the game's rows, 50 high, five of them in the window; the face in the figure's place */
#define PT_IT_FACE_X 41.7f       /* the drawn left edge, 262 px */
#define PT_IT_FACE_MID 25.0f
#define PT_IT_FACE_PX 84.0f
#define PT_IT_AIL_X 290.0f       /* an ailment sign, one at a time: on the job's line, under the level */
#define PT_IT_AIL_Y 28.0f
#define PT_MG_AIL_X 405.0f
#define PT_MG_AIL_Y 11.0f
/* the hero's face on such a page, or 0: there is no picture, or the player wants none. u0, v0: where a host picture's window pixel 0, 0 lies there (game units,
 * measured; with the slide of a hero coming in); mid_px: PT_MID_*. ko: grey; low: a little darker */
int portraits_hero_face(int id, int ko, int low, float u0, float v0, float mid_px);
/* THE PAGES WITH THE SMALL PORTRAITS AND THE HD HEADS (owner 12-31, sheets menu-1 .. 14): the picture's middle on the middle of the text beside it, a few texts moved so both stand in the middle of their
 * window. Only while one of the two is shown (portraits_crop_on): with the sprites, or a pack that has only the large ones, every text stays where it was. Window pixels at 1280 x 720 */
int portraits_pixel_on(void);  /* the small pixel ones are shown */
int portraits_crop_on(void);   /* they or the HD heads */
int portraits_crop_has(int member);
int portraits_status_top(void);  /* PT_ST_TOP_Y0 or PT_PX_ST_TOP_Y0 */
#define PT_PX_SIZES(X)  /* the room for the picture, and how much lower the text stands in the player's own font (measured with the pixel font) */ \
    X(ROW, 120, 2)        /* the main menu's rows, and all the others like them */ \
    X(STATUS, 160, 1.4f)  /* Status and the page beside it */ \
    X(TOP, 120, 1.4f)     /* the top window of Job, Ability, Magic */ \
    X(EQUIP, 160, 1.4f)   /* .. of Equipment */ \
    X(ITEM, 80, 1.4f)     /* who gets the item */ \
    X(CAST, 60, .7f)      /* whom the spell is cast on */
enum {
#define X(n, px, font) PT_AT_##n,
    PT_PX_SIZES(X)
#undef X
    PT_AT_N
};
float portraits_font_dy(int where);  /* .. that, in game units; 0 with the game's own font */
int portraits_crop_face(int id, int ko, int low, float mid_u, float mid_v, int where);  /* its middle at mid_u, mid_v (game units); a member without one: the large one, as high */
#define PT_PX_ROW_MID 133.9f     /* a member row: the middle from the row's left, front row (the back row: PT_ROW_BACK further) .. */
#define PT_PX_ROW_MID_Y 64.7f    /* .. and from its top */
#define PT_PX_SAVE_MID 101.5f    /* the page that asks before a save is loaded or written over */
#define PT_PX_SAVE_MID_Y 66.7f
#define PT_PX_HERO_MID 150.0f    /* one hero's top, sideways: the middle of the room before the text */
#define PT_PX_JOB_Y 102.4f       /* .. the text's middle: Job */
#define PT_PX_AB_Y 104.0f        /* .. Ability, Magic */
#define PT_PX_EQ_Y 145.3f        /* .. Equipment */
#define PT_PX_ST_Y 158.7f        /* .. Status */
#define PT_PX_ST_TOP_Y0 100      /* Status: PT_ST_TOP_Y0, and with it the rows of the upper part */
#define PT_PX_EQ_NAME_DY 11.2f   /* Equipment: the name and the job so far below the lines of the slots (game units) */
#define PT_PX_IT_MID 64.6f       /* Item, who gets it (game units): the middle, 305 px .. */
#define PT_PX_IT_MID_Y 25.7f
#define PT_PX_IT_TEXT_DX -21     /* .. the texts, and the ailment sign */
#define PT_PX_CAST_MID 530.0f    /* Magic, on whom */
#define PT_PX_CAST_MID_Y 17.65f  /* (game units) */
/* THE LARGE ONES (owner 12-31): what they stand lower (window pixels at 1280 x 720) than up to 0.9.7, to be on the middle of the text beside them; texts, size and the place sideways as they were.
 * Equipment and the naming page: not moved */
#define PT_HD_ROW_DY 4.7f        /* the member rows */
#define PT_HD_SAVE_DY 6.7f       /* .. on the page that asks before a save is loaded or written over */
#define PT_HD_JOB_DY -4.5f
#define PT_HD_AB_DY -2.5f        /* Ability, Magic */
#define PT_HD_ST_DY 2.7f         /* Status and the page beside it */
#define PT_HD_IT_DY 1.3f
#define PT_HD_CAST_DY -0.7f
int portraits_face_at(int id, int ko, int low, float left_u, float mid_v, float size_px);  /* any size: the drawn left edge and the middle, in game units */
void portraits_no_face(int none);  /* the Equipment page: this hero has no face: the game's figure stands there */
/* the bottom window's lines: portraits_low_next(big): the DrawStringMultiLine that comes now is one of them (big: the game's size is 16); ctrlui_w.c asks at the
 * call's block and lines */
void portraits_low_next(int kind);
void portraits_low_block(int lines, int w);  /* w: the widest line, only for the test log */
int portraits_low_on(void);        /* the line that comes now is one of them */
int portraits_low_join(void);      /* it is 1: the line another one follows on, 2: that one; 0: a line of its own */
int portraits_low_line(int y);     /* its y (y: the game's); the next line's turn */
void portraits_low_line_end(void);
int portraits_low_rec(int id);     /* a layout record that is such a text: 1, big: 2, only a third line goes on after the second: 3; 0 none */
uint8_t *portraits_member_px(int member);  /* member-NN.png as 160 x 160 RGBA for a page the host draws (host/namepage.c), or NULL: none, or the player wants no menu portraits; the caller frees it */
uint8_t *portraits_member_any(int member);  /* the same, whatever the setting says (its example in the settings menu) */
int portraits_item_pick(void);  /* the Item page is open and shows faces */
int portraits_faces_on(void);  /* the controller look's pages show faces now: the switch is on and the pack is there */
int portraits_cast_rows(int set);  /* 1 / 0: the heroes' rows of the Magic page are drawn from here on / no more; -1 = only ask */
/* THE EQUIPMENT PAGE (ORCH's drawing, 12-26; equippage.c). A window's x = px / 1.875 - 21.3, its top y = py / 1.875 - 15.6; texts: measured on the page */
#define PT_EQ_TOP_BOX {0, -5, 640, 133}     /* record 0xa4: 40 .. 1238 px, 20 .. 270 px: the face, the name, the five slots */
#define PT_EQ_LIST_BOX {0, 130, 352, 143}   /* record 0xa3: 40 .. 700 px, 274 .. 540 px */
#define PT_EQ_STAT_BOX {354, 130, 286, 143} /* record 0xa2 (the slots' window of the game's page): 704 .. 1238 px */
#define PT_EQ_LOW_BOX {0, 275, 640, 61}     /* record 0xa5: 544 .. 660 px */
#define PT_EQ_TEXT_BOX {19, 279, 602, 53}   /* record 0xcd: the description, up to three lines (PT_LOW_Y) */
#define PT_EQ_ROWS_G 1           /* six lines in the list: (143 - 4) / (5 + 1) = 23 units */
#define PT_EQ_LINES 6
#define PT_EQ_NAME_PX 28.0f
/* (owner 12-26) the name, the job and "Double Hand" / "Dual Wield" beside the face, on the lines of the slots 2, 3, 4 */
#define PT_EQ_FIG_X 56           /* the figure's record 0xb1 for PT_HERO_FIG_PX, PT_MID_EQ_PX (measured) */
#define PT_EQ_FIG_Y 60
#define PT_EQ_NAME_ROOM 134      /* longer: smaller */
#define PT_EQ_SLOT_Y0 4.5f       /* the five slots: their lines at 49 px + 48 i */
#define PT_EQ_SLOT_STEP 25.6f
#define PT_EQ_LABEL_X 261        /* 529 px */
#define PT_EQ_LABEL_ROOM 50
#define PT_EQ_ICON_X 343         /* an item's sign, middle 697 px; its name 24 units further right (record 0xbe) */
#define PT_EQ_HAND_X 312
#define PT_EQ_ITEM_ROOM 152      /* an item's name there: clear of the tab; longer: smaller */
#define PT_EQ_HAND_Y -26         /* the hand against a slot's PT_EQ_SLOT_Y0 line: its y for DrawCursor (measured) */
#define PT_EQ_COUNT_X 298        /* an item's count: right edge 598 px, clear of the arrows that say the list goes on */
#define PT_EQ_LIST_NAME 226      /* room for an item's name in the list */
#define PT_EQ_STAT_X {366, 501}  /* the two columns of stats: labels at 726 px and 980 px */
#define PT_EQ_STAT_Y0 140.5f     /* .. their lines at 306 px + 50 i */
#define PT_EQ_STAT_STEP 26.67f
#define PT_EQ_STAT_ROOM 56       /* a stat's label */
#define PT_EQ_VAL_DX 78          /* the value now: right edge, from the label's x */
#define PT_EQ_ARROW_DX 87        /* the arrow */
#define PT_EQ_NEW_DX 121         /* the new value: right edge */
#define PT_EQ_BETTER 0x6eeb78ffu
#define PT_EQ_WORSE 0xff786effu
int portraits_wants_width(int id);  /* textfit: portraits_row_text needs this record's string's width */
/* a page's tab (its title window: padui.c) stands in the window's top right corner, PT_PAGE_TAB_BOX: 1 = these are to be used for the title record `id` */
int portraits_title_box(int id, int *x, int *y, int *w, int *h);  /* *y, *h: the usual title window's on entry */
/* the words of the Status page and the page beside it that the game has not, or not in every language, all in this one place (portraits.c): ours, or 0 and
 * *id = the game's string. PT_SW_TITLE is the name of the page beside Status, in its tab and in the key line (never 0) */
enum { PT_SW_TITLE, PT_SW_JOB, PT_SW_JOB_ABIL, PT_SW_OWN_ABIL, PT_SW_COMMANDS, PT_SW_N };
const char *portraits_status_word(int k, int *id);
uint64_t portraits_title_str(int id);  /* the status page's first view: the tab reads the main menu's own "Status" (ORCH 12-26); 0 = the title as it is */
uint32_t portraits_white(void);  /* a white 1 x 1 texture: plain lines and boxes with gl1_host_quad and its tint */
uint32_t portraits_dots(void);   /* a strip 512 x 1: 3 texels white, 5 see-through, and so on: a dotted line is one quad of its part (1 texel = 1 px at 1280 x 720) */
/* THE STATUS PAGE'S LINES (drawing B), window pixels at 1280 x 720 */
#define PT_ST_LINE_RGB 150, 170, 225   /* the plain lines, 2 px: across at PT_ST_LINE_Y from PT_ST_LINE_X0 to _X1, upright at PT_ST_LINE_VX between them */
#define PT_ST_LINE_Y {304, 588}
#define PT_ST_LINE_X0 60
#define PT_ST_LINE_X1 1218
#define PT_ST_LINE_VX 795
#define PT_ST_DOT_RGB 120, 140, 215    /* the dotted lines under the rows: 3 px dots every 8 px, PT_ST_DOT_DY below a row's middle */
#define PT_ST_DOT_DY 19
#define PT_ST_ROW_Y0 340               /* the stats' (and the commands') first row's middle, the rows PT_ST_ROW_STEP apart */
#define PT_ST_ROW_STEP 50
#define PT_ST_STAT_COLS {{90, 390}, {460, 760}}  /* the two stat columns: from .. to */
#define PT_ST_CMD_X0 820                /* the commands: the word "Commands" on the stats' first line (PT_ST_ROW_Y0) at this x; the left column there too */
#define PT_ST_CMD_X1 1020               /* the right column */
#define PT_ST_CMD_W 180                 /* a command row's dotted line */
#define PT_ST_CMD_ROOM 188              /* a command name's room: a longer one is drawn smaller */
#define PT_ST_CMD_Y 390                 /* up to eight commands: four a column, PT_ST_CMD_STEP apart */
#define PT_ST_CMD_STEP 50
#define PT_ST_CMD_Y9 384                /* nine or ten: five a column */
#define PT_ST_CMD_STEP9 40
#define PT_ST_CMD_Y11 380               /* eleven (the page beside Status, with Defend and the row change): six a column */
#define PT_ST_CMD_STEP11 35
#define PT_ST_JOB_ROOM 150              /* the word "Job" */
#define PT_ST_PIC_X 150                 /* the hero's picture: the middle of its corner */
#define PT_ST_PIC_Y 164
#define PT_ST_FACE_PX 200
#define PT_ST_FIG_SCALE (4.0f / 3)      /* the game's figure: so much bigger than the game draws it (five window pixels to one of its own at 1280 x 720), rounded to whole pixels */
#define PT_ST_FIG_TEXEL 2               /* .. one of its pixels in game units */
#define PT_ST_FIG_X 72                  /* .. its record's place (0xd4) */
#define PT_ST_FIG_Y 56
#define PT_ST_FIG_DX -15                 /* .. from its record's place to the middle of the corner (game units, measured) */
#define PT_ST_FIG_DY 14
#define PT_ST_TOP_X0 820                /* the right block (EXP, TNL, JP, JLV, AP): its rows' dotted lines from .. */
#define PT_ST_TOP_X1 1200               /* .. to; the rows' middles at PT_ST_TOP_Y0 + PT_ST_TOP_STEP i */
#define PT_ST_TOP_Y0 108
#define PT_ST_TOP_STEP 42
#endif
