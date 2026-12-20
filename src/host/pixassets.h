/* One "Import pixel assets" (owner 12-19): one pick (a folder, a .zip, or any file in the folder) holding the Final Fantasy Legends
 * (i-mode) downloads (Keitai World chapter folders: .sp / .jar / .jam -> pix2010.c's conversion), the player's own art and font
 * (an art handoff with Inventory.csv, PNGs named like the game's textures, .ttf / .otf -> custom_assets.c), or both. One progress, one
 * summary page. Used by F1 > Game and the first start's pixel step. */
#pragma once
#include "custom_assets.h"
#include "bluepage.h"

typedef struct {
    int imode, imode_rc;        /* i-mode downloads found / pix2010_import's rc (0 = ok) */
    int custom, custom_rc;      /* art or fonts found / custom_import's rc (0 = ok) */
    custom_report_t cu;         /* the custom part's report */
    char imode_msg[8192];       /* pix2010_import's messages */
    char error[300];            /* nothing found / could not read */
    char pick[1200];
} pa_report_t;
int pa_import(const char *pick, pa_report_t *r);  /* on a thread; 0 = at least one part imported */
int pa_progress(void);                            /* 0..100 while pa_import runs */
enum { PAP_CHOOSE, PAP_FAILED, PAP_DONE };
#define PAP_TITLE "Adding pixel assets"
#define PAP_PHASE "Converting and copying the pixel assets"
#define PAP_NOTE "This takes about a minute."
/* the pages: CHOOSE (btn = the pick button's words), FAILED (choose again / back), DONE (btn: "Back to the game" / "Start game";
 * ingame: the game runs, the new art shows from the next map) */
void pa_page(bp_page_t *p, int which, const char *btn, const pa_report_t *r, int ingame);
