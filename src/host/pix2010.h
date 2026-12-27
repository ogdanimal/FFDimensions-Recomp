/* Pixel mode import (docs/PIXEL-MODE-ENGINE.md, job W41): the player's own FF Legends (2010 i-mode) downloads -> 1.2.0-shaped images in
 * <data dir>/pixel2010/ (one PNG per 1.2.0 file name, the 2010 pixels at 2x nearest) + manifest.txt. Nothing of the 2010 game is
 * shipped: the import reads only the player's files. Needs the game's files imported first (the converter reads their sizes): 1.2.0's or
 * 1.1.3's, see pix2010_game_obb. */
#pragma once
#include <stddef.h>
#include "bluepage.h"

/* folder: the Keitai World folder (searched for <chapter>/sp/<name>.sp, the .jar / .jam next to each in ../bin). Writes one line per chapter
 * (and a summary) to msg. 0 = the pack was written, nonzero = nothing changed (msg says why). */
int pix2010_import(const char *folder, char *msg, size_t n);
int pix2010_progress(void);         /* while the import runs on another thread: 0..100 */
void pix2010_coverage(int *n95, int *maps);  /* after a good import: maps drawn in pixel art, of all */
/* tests only, never offered to players (owner 12-16): */
void pix2010_set_pack(const char *assets);  /* a Jorsal1-format pack's assets folder (credit u/Jorsal1), "" = none; before the import */
int pix2010_btlbg(const char *outdir);
uint8_t *pix2010_sheet(int v113, const char *name, int *w, int *h);  /* a game picture from the player's obb (RGBA, texture size; free()) */  /* tests only: the i-mode battle backgrounds alone into outdir; how many */
int pix2010_colours_px(const char *name, uint8_t *px, const uint8_t *hd, int w, int h);  /* pixpack_recolour: a picture in memory in 1.2.0's colours */
void pix2010_topup(void);          /* a pack from before the battle backgrounds: makes them once (before FFD_PIXEL_DIR is set) */
void pix2010_set_standins(const char *dir);  /* our stand-in pack ("ffd-standin"), "" = none; before the import */
/* issue #18: the menu / save-list strips fldchr<id>_<k>_1 made from the pixel sheets in dir (any importer's folder); a strip already there
 * is kept; mf (or NULL) gets a manifest line each. How many were made */
struct SDL_IOStream;
int pix2010_portraits(void *obb, const char *dir, struct SDL_IOStream *mf);
int pix2010_colours_art(void *obb, const char *art, const char *out);  /* owner 12-20: the player's art recoloured (custom/c120) */
int pix2010_remove(void);            /* owner 12-20 (Remove pixel art): deletes <data dir>/pixel2010; 0 = gone */
/* the converter's version, written to <pack>/converter.txt; raise it when the pictures change: the settings then ask once for a new import
 * (settings_ui.c art_update_poll). 2 = 0.7.6 (the women's jobs, the same colours on every platform), 3 = KO and wave poses in full (B149),
 * 4 = the drake's and the eagle's wings in full (issue #31) */
#define PIX2010_CONVERTER 4
#define PIX2010_COLOURS 2     /* the rules of Colours = HD Redrawn (colours_core), noted in every c120/made.txt; 1 = up to v0.7.6 (no note), 2 = issue #22. Another
                               * number: the art sets' recoloured copies are made again at a start (custom_recolour); the conversion's come with PIX2010_CONVERTER */
const char *pix2010_source(int i);  /* the .sp files the last import used, by their paths; NULL after the last (packkeep.c) */
int pix2010_converter(void);        /* the imported pack's; 0 = none, or from before 0.7.6 */
void pix2010_recover(void);         /* at start, before pix2010_ready: an import that was cut off between its two renames (artstore.h) */
/* The game files that art is made from and checked against (public issue 27, 12-25): 1.2.0's when they are imported, else 1.1.3's. Either
 * will do, and nothing is made again when the other version comes later: every picture and every map file of 1.1.3's .obb is in 1.2.0's
 * byte for byte (compared 12-25: 2,132 pictures; 1.2.0 has five more, its screen border and a title cloud, which no art code reads). With
 * 1.2.0 there the result is the one of before, byte for byte. */
int pix2010_game_ready(void);       /* 1 = a version's game files are imported */
void *pix2010_game_obb(void);       /* their .obb, opened (ffobb_close); NULL = no version is imported, or none is whole and can be read */
int pix2010_ready(void);            /* <data dir>/pixel2010/manifest.txt exists */
const char *pix2010_dir(void);      /* <data dir>/pixel2010 */

/* the import's pages (bluepage.h), the same at the first run (import.c) and in the F1 menu (settings_ui.c); texts approved by the owner 12-16.
 * CHOOSE: a, rc unused; FAILED: a = the "Folder: ..." line, rc = pix2010_import's; DONE: a = the button's label, rc 1 = in the game */
enum { PIXP_CHOOSE, PIXP_FAILED, PIXP_DONE };
#define PIXP_TITLE "Adding pixel art"
#define PIXP_PHASE "Converting the pixel art"
#define PIXP_NOTE "This takes less than a minute."
const char *pix2010_failed(int rc, const char **text);  /* after a failed import: the title, *text = the line below; no internal paths */
void pix2010_page(bp_page_t *p, int which, const char *a, int rc);
