/* cmdlay.h: the main-menu layout system shared by both engines (1.2.0 enhance.c, 1.1.3 enhance113.c): widescreen +dx on the layout.dat records
 * and, with the controller UI, the single text list of the ten command records 0x33..0x3c (docs/NOTES.md step 4a, docs/V113-CTRLUI.md Lb1b item 4B).
 * Engine access goes through cui_eng.h only. */
#ifndef CMDLAY_H
#define CMDLAY_H
#include <stdint.h>
void cmdlay_sync(int dx, int cmd);   /* every frame before render: dx = widescreen margin, cmd = ctrlui_active() */
void cmdlay_scope(int on, int dx);   /* around DrawMainMenu / InitMenuItemCtrl (dx = the current ws_dx()) */
void cmdlay_member_scope(int on);    /* around DrawMemberInfo */
int cmdlay_member_rows(void);  /* v0.1.5: DrawMemberInfo draws the HP / MP and JLV / AP blocks together (ctrlui_w.c) */
/* our own row of the main menu, "Bestiary", controller look only. The game knows nothing of it: its entry (MenuClass + 0x20) stays the one the hand came from */
int cmdlay_own_row(void);      /* 1 = the hand is on it */
void cmdlay_own_draw(uint64_t gfx);  /* right after DrawMainMenu's body, before cmdlay_keep_end; both engines */
int cmdlay_own_hand(void);     /* how much lower the main menu's hand is drawn for it (0 = the hand is not on it) */
int cmdlay_own_drawing(void);  /* the record that is drawn now is this row: its text is menu_label_str(CMDLAY_OWN) */
int cmdlay_own_at(float x, float y);  /* a point in the menu's units is on it */
void cmdlay_own_take(void);    /* the hand goes there (a click) */
int cmdlay_own_zone(int id);   /* the touch look: this entry of the game's table of buttons is our "Bestiary" button */
int cmdlay_own_tapped(void);   /* .. and it was tapped just now; reads the game only */
enum { CMDLAY_OWN = -2 };
const char *cmdlay_own_word(void);  /* its text in the game's language, the bestiary page's title too */
void cmdlay_row_step(int d);   /* main menu, controller look: the hand one row up (-1) or down (1), as the rows are shown */
uint64_t menu_label_str(int id, uint64_t str);  /* textfit.c / textfit113.c: what the main menu shows for that record: str, or "Save (3 left)" with limited saving; CMDLAY_OWN: our own row's */
int cmdlay_menu_state(void);   /* the page's state (MenuClass + 0x40; the Job page: 0 popup, 1 picking, 2 the change preview, 10 a dialog) */
void cmdlay_rec_dump(int from, int to);  /* TEST: records from .. to of the table into the log (type, parameter, x, y, w, h, flags) */
void cmdlay_page_recs_sync(void);  /* portraits: the pages' windows in the layout table, as the page wants them now */
int cmdlay_menu_mode(void);    /* the menu's page while it is up (0 main, 6 status), else -1 */
int cmdlay_rec_xy(int id, int *x, int *y);  /* a layout record's own place */
int cmdlay_status_view(void);  /* the status page: 0 the stats, 1 equipment and abilities */
uint64_t cmdlay_rec_string(int id);  /* a type 1 record's text (the game's pointer) */
int cmdlay_pick_fill(int x, int y, int w, int h);
int cmdlay_title_x(void);  /* finding 14: the sub-menu title windows' x (8 at 4:3, 0 with side room) */
int cmdlay_keep_begin(int mode);  /* issue #20: around DrawMainMenu's body, the mode to draw */
void cmdlay_keep_end(void);
int cmdlay_id_patched(int id);       /* the record of this id moves with the layout (AddWidget leaves it alone) */
int cmdlay_wanted(int dx);           /* the scope hooks have something to do */
void cmdlay_list_note(int k, uint64_t item);  /* AddItem of the main page's party list (k 0) / member-pick list (k 1) */
int cmdlay_pick_name(uint64_t item);   /* 1 = a row of the member-pick list: not drawn in the controller look */
int cmdlay_jobpop_on(void);
void cmdlay_jobpop(void);           /* every frame: finding 19, the Job page's choice box in the controller look (layout.dat 0x43 / 0x45 / 0x46) */
void cmdlay_name(void);             /* every frame before render: the name entry screen's controller-mode column (layout.dat 0x15d..0x161) */
void cmdlay_save(int on);            /* every frame: the compact save list's slot records 0x120..0x138 (on = rt_save_compact()) */
void cmdlay_itempills(int dy);       /* every frame: the Item page's Use / Discard buttons (0x93 / 0x95), dy lower like Organize and Back */
void cmdlay_cfgbody(void);           /* every frame: config page 0's body record 0x19a one row shorter in controller mode */
int cmdlay_dx(void);               /* the dx the records were last synced to */
void cmdlay_saveinfo_list(int on);   /* 1.1.3 hooks: on around DrawSaveSlotInfo's member list draw (backlog #2) */
float cmdlay_saveinfo_arrow_y(float y);  /* the list's down arrow y: SAVEINFO_ARROW_DY lower inside that draw, else y */
int cmdlay_place_room(int *left);    /* issue #12: inside DrawMainMenu, controller look: the place name's x (*left) and room; 0 = the game's layout */
#endif
