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
int cmdlay_pick_fill(int x, int y, int w, int h);
int cmdlay_title_x(void);  /* finding 14: the sub-menu title windows' x (8 at 4:3, 0 with side room) */
int cmdlay_keep_begin(int mode);  /* issue #20: around DrawMainMenu's body, the mode to draw */
void cmdlay_keep_end(void);
int cmdlay_id_patched(int id);       /* the record of this id moves with the layout (AddWidget leaves it alone) */
int cmdlay_wanted(int dx);           /* the scope hooks have something to do */
void cmdlay_list_note(int k, uint64_t item);  /* AddItem of the main page's party list (k 0) / member-pick list (k 1) */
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
