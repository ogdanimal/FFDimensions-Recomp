/* Custom asset import (owner 12-18, docs/CUSTOM-ASSETS-PLAN.md): the player's own pictures and font, from a folder or a .zip, copied into
 * <data dir>/custom/ (art/<texture name>.png, fonts/<file>, import.txt). Nothing of anyone's art or font is shipped: the player imports it.
 * The engine side: pixpack.c (FFD_CUSTOM_DIR, before the i-mode pack) and font.c (FFD_FONT_FILE, the game's text). */
#pragma once
#include <stddef.h>

const char *custom_dir(void);      /* <data dir>/custom */
int custom_ready(void);            /* the first set is there (custom/import.txt) */
int custom_own_there(void);        /* the own set is there */
int custom_own_pending(unsigned *fresh, unsigned *moved);  /* own pictures came and the settings do not show them yet: the kinds for settings_own_import. 1 = yes */
void custom_own_shown(void);       /* the settings have it */
int custom_any(void);              /* any art set, the player's own too (PXSET_OWN: custom.sets/own) */
const char *custom_styles_dir(void);  /* the folder with the menu styles: the pack's, else the own set's */
int custom_styles(void);           /* the imported menu styles: 1 thin | 2 thick */
int custom_font_file(char *out, size_t n);  /* the imported font's path; 0 = none */
int custom_recolour(int check);     /* the art sets' recoloured copies made by older rules, again (check: only whether there are any); slow */
void custom_groups(int force);      /* custom/groups.txt: each picture of the player's art against the i-mode conversion (pixpack.c) */
void custom_env(void);             /* at start, before the engine loads: FFD_CUSTOM_DIR / FFD_FONT_FILE when they exist */

/* pick: a .zip, a folder, or any file inside the folder (its folder is used). Runs on a thread (about a minute for a full set).
 * A pack (its Set.txt has an id) replaces the set of that id as a whole and nothing else. Anything without an id is the player's own and is added to
 * the own set (same name = replaced); so are own pictures that an older version left in custom/, before anything takes that place.
 * 0 = imported; nonzero = nothing changed. The report is filled either way. */
#define CUSTOM_KINDS 7
#define CUSTOM_SETS 4
typedef struct {
    int n[CUSTOM_KINDS], total;     /* pictures used per kind (custom_kind_name), all */
    char font[96]; int font_chars;  /* the font used ("" = none) and how many characters it has */
    int nkept, nheld, nunknown, nsize, ndamaged, nmissing, nfonts;  /* skipped: kept originals, held for review, unknown names, wrong sizes, damaged files; fonts found */
    int nvariants;                  /* map-sheet versions for one map (Variants/<set>/Map-assignments.csv) */
    int nstyles;                    /* i-mode menu styles (Menu-styles: thin, thick) */
    int font1;                      /* the first import with a font: it is turned on (0: there was one before, and the player's choice stays) */
    int style1;                     /* the first import with menu styles: the one that goes on with it (owner 12-23), 1 thin, 2 thick; 0 = there were some before, or none came */
    char kept[400], held[400], unknown[400], size[400], damaged[400], missing[400];  /* missing (owner 12-19): listed in Inventory.csv, no file */  /* the first names of each, ", " between them */
    char error[300];                /* when nothing changed: why */
    int own;                        /* the player's own pictures or font, no pack: they went to the own set (custom.sets/own) */
    unsigned own_new, own_moved;    /* kinds (1 << PXC_*), for settings_own_import: added now; own pictures of an older version, put into the own set now */
    int nsets, nsetbad, mixed;      /* the art sets of the pack (artsets.h): added (a hidden one only when it is one artist's own), not added; its Mixed list */
    struct { char name[24]; int total; } set[CUSTOM_SETS];  /* name "" = a set without a Set.txt */
    char seterr[300];               /* the first one that was not added: why */
} custom_report_t;
int custom_import(const char *pick, custom_report_t *rep);
void custom_begin(void);            /* one import starts: the limits on what its zips may hold (pixassets.c, then custom_import_part) */
int custom_import_part(const char *pick, custom_report_t *rep);
int custom_progress(void);         /* 0..100 while custom_import runs */
const char *custom_kind_name(int k);
int custom_remove(void);           /* every art set */
int custom_remove_set(const char *id);  /* one (artsets.h); with fewer than two left Mixed and its hidden sets go too */
/* owner 12-20: bumped by every pixel art import / removal; the settings read what the art holds again (settings_ui.c pinv) */
void custom_art_changed(void);
int custom_art_gen(void);
int custom_unzip_mem(const void *zip, size_t len, const char *dest, char *err, size_t en);  /* the same from memory */
int custom_unzip(const char *zip, const char *dest, char *err, size_t en);  /* a whole .zip into dest (pixassets.c); 0 = ok */
void custom_rm_tree(const char *p);           /* deletes <data dir>/custom; 0 = gone */
