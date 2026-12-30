/* sig-make BYTE FILE: FILE's .minisig on stdout, as minisign writes it; sig-make BYTE key: the public key. For tests: the "secret" key is 32 times BYTE */
#include "../../src/third_party/monocypher/monocypher-ed25519.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void b64(const uint8_t *d, size_t len, char *o) {
    static const char a[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (size_t i = 0; i < len; i += 3) { const uint32_t v = (uint32_t)d[i] << 16 | (i + 1 < len ? (uint32_t)d[i + 1] << 8 : 0) | (i + 2 < len ? d[i + 2] : 0); *o++ = a[v >> 18]; *o++ = a[v >> 12 & 63]; *o++ = i + 1 < len ? a[v >> 6 & 63] : '='; *o++ = i + 2 < len ? a[v & 63] : '='; }
    *o = 0;
}
int main(int c, char **v) {
    uint8_t seed[32], sk[64], pk[32], k[42], s[74], h[64], over[90], all[64]; char a[120], b[100];
    if (c < 3) return 2;
    memset(seed, atoi(v[1]), 32); crypto_ed25519_key_pair(sk, pk, seed);
    memcpy(k, "Ed12345678", 10); memcpy(k + 10, pk, 32); b64(k, 42, a);
    if (!strcmp(v[2], "key")) { puts(a); return 0; }
    FILE *f = fopen(v[2], "rb"); static uint8_t t[100000]; size_t n = f ? fread(t, 1, sizeof t, f) : 0;
    memcpy(s, "ED12345678", 10); crypto_blake2b(h, 64, t, n); crypto_ed25519_sign(s + 10, sk, h, 64);
    memcpy(over, s + 10, 64); memcpy(over + 64, "test", 4); crypto_ed25519_sign(all, sk, over, 68); b64(s, 74, a); b64(all, 64, b);
    printf("untrusted comment: test\n%s\ntrusted comment: test\n%s\n", a, b); return 0;
}
