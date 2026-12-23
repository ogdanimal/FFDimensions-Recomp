/* Where the pixel art pack is offered, and which file it is (docs/orch/DOWNLOAD.md section 9): from release/pack-source.txt at build time. Empty on
 * every work branch: pack_source() is NULL then, no button, and the pages are as before v0.8.0 */
#pragma once
#include "../runtime/testhooks.h"
#include "ffd_packsrc.h"
#define FFD_NET (FFD_PACK_ON || FFD_TEST_HOOKS)  /* the network code: with an address, or in a test build. A release without an address has none */
typedef struct {
    const char *drive, *page;     /* the download, the page for the browser */
    const char *sha256, *list;    /* of the zip; of the Pack.txt inside it (for an unpacked folder) */
    const char *file;             /* its name on that page */
    long long size;
} pack_source_t;
const pack_source_t *pack_source(void);
