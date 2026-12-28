/* The player's pixel art sets (docs/orch/MIX-AND-MATCH.md): custom/ is the first ("complete"), custom.sets/<id>/ the further ones with the same
 * folders inside, custom.sets/mixed/Mixed.txt the list "Mixed". Which picture shows: src/runtime/pixpack.c */
#pragma once
#include <stddef.h>
#include "../runtime/pixpack.h"

#define ARTSETS_MAX 24
typedef struct { char id[PXSET_ID], name[24], maker[48]; int order, hidden; } artset_t;  /* hidden: only for Mixed, not offered as a choice */

int artset_id_ok(const char *id);                 /* small letters, digits, hyphens; not a name Windows keeps for a device */
int artset_read(const char *file, artset_t *s);   /* a Set.txt; 0 = read, with a usable id and name */
int artsets(const artset_t **list);               /* the sets installed, by order (hidden ones too); read again after custom_art_changed */
int artsets_choice(void);                         /* 1 when there is something to choose between: Mixed and the sets that are not hidden, two or more */
int artset_mix_uses(const char *id);              /* 1 = Mixed.txt takes pictures from this set (or it is its default): without it there is no mix */
int artsets_several(void);                        /* 1 with two sets or more that are not hidden: one of them can be removed alone */
int artset_mixed(void);                           /* Mixed can be used: its list, its default set and one more set are there */
/* custom.sets/mixed/Rows.txt (docs/orch/PACK-LAYOUT.md): which choices the pack offers on a row ("pack", or a kind as in pixel_source_<kind>).
 * ids: those of the line, in its order; returns how many, -1 = nothing said about this row: it lists all sets */
int artset_row(const char *row, const char *ids[ARTSETS_MAX]);
int artset_spoken(const char *id);                /* 1 = that list speaks for this set (its "sets=" line): it is offered where a row's line names it */
#define ARTSET_FFL "FFLegends pack"               /* the first set's own name in its Set.txt: what is compared (artsets.c, packnews.h) */
const char *artset_say(const char *name);         /* a set's name as the player reads it: ARTSET_FFL is "ogdanimal" (owner 12-27), in every pack, old or new */
const char *artset_name(const char *id);          /* for the player: "ogdanimal", "Pixel Mix", "i-mode" */
const char *artset_dir(const char *id, char *out, size_t n);  /* the set's folder (custom, custom.sets/<id>) */
/* for both engines and settings.c (settings_art_set), at start and after every change: FFD_SETS_DIR (when there are further sets), FFD_SETS
 * (",id,id," with "mixed", hidden ones not) and FFD_SETS_DEFAULT (what "Pixel art" shows: Mixed when it can be used, else the first set) */
void artsets_env(void);
