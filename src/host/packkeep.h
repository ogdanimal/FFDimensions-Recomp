/* The kept zip (docs/orch/MIX-AND-MATCH.md section 5): after an import that held i-mode downloads, what was imported stays in <data>/pack/pack.zip.
 * A later version with a better converter makes the i-mode pictures again from it, by itself and in the background; the player is not asked. Only
 * that part: the art sets do not depend on the converter, and the player may have added others since */
#pragma once
#include <stddef.h>
#include <stdint.h>
#define PK_MAX (200ll << 20)                             /* larger ones are not kept */

/* one import at a time, whoever starts it (the importers use fixed buffers and folder names): pixassets.c, settings_ui.c, the rebuild */
void pk_lock(void);
void pk_unlock(void);

/* both during an import (pk_lock held): 0 = kept */
int pk_keep_zip(const void *zip, size_t len);
int pk_keep_folder(void);                                /* the downloads pix2010_import read last, as a zip of our own */

long long pk_size(void);                                 /* bytes; 0 = nothing kept. Looked up once, and after every change */
int pk_kept(char sha256[65]);                             /* 1 = a zip is kept; the checksum it was noted with */
int pk_remove(void);                                     /* 0 = gone */

int pk_rebuild(void);                                    /* 1 = started; 0 = not possible, or tried twice with this version; -1 = not now (battery) */
int pk_recolour(void);                                   /* 1 = started: only the art sets' recoloured copies, when older rules made them */
int pk_recolouring(void);                                /* that is what runs */
int pk_running(void);
int pk_poll(void);                                       /* every frame: 1 once, when new pictures are there */
int pk_failed(void);                                     /* the rebuild of this session did not work */
