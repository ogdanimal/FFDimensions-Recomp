/* Unpacked pictures kept in memory: see artkeep.c. Every function may be called from any thread */
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { const char *path; const uint8_t *bytes; uint64_t size, time, hash; } artkeep_key;  /* it points to the caller's path or bytes */
int artkeep_key_file(artkeep_key *k, const char *path);  /* a file: its path, size and time of the last change. 0 = there is no such file */
void artkeep_key_bytes(artkeep_key *k, const uint8_t *bytes, size_t n);  /* a packed picture in memory: all its bytes */
/* the picture as unpacked, w x h RGBA, before anything is done to it. Read only, and valid until artkeep_give_back(ref). NULL = not there: unpack it as ever */
const uint8_t *artkeep_take(const artkeep_key *k, int *w, int *h, void **ref);
void artkeep_give_back(void *ref);  /* NULL is fine */
/* px (stb_image's or malloc's) belongs to the store from here on, also when it is not kept (there already, too large, forgotten since `round`) */
unsigned artkeep_round(void);  /* ask before the file is read */
void artkeep_put(const artkeep_key *k, int w, int h, uint8_t *px, unsigned round);
size_t artkeep_limit(void);  /* bytes it keeps at most; 0 = switched off (a test) */
void artkeep_forget(void);     /* everything out: other art, an import, the system is short of memory */
/* the PNG in `file` (len bytes) through the store: taken, or unpacked and put. NULL = it cannot be read (stbi_failure_reason) */
const uint8_t *artkeep_png(const artkeep_key *k, const uint8_t *file, size_t len, int *w, int *h, void **ref);
#ifdef __cplusplus
}
#endif
