/* SHA-256 (src/runtime/sha256.c) */
#ifndef FFD_SHA256_H
#define FFD_SHA256_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { uint32_t h[8]; uint64_t len; uint8_t buf[64]; int n; } sha256_t;
void sha256_init(sha256_t *s);
void sha256_update(sha256_t *s, const uint8_t *p, size_t n);
void sha256_hex(sha256_t *s, char out[65]);  /* finish: 64 lowercase hex digits + NUL */
#ifdef __cplusplus
}
#endif
#endif
