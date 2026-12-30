/* see update_sig.h; test: tools/ci/update-sig-test.c */
#include "update_sig.h"
#include "../runtime/testhooks.h"
#include "../third_party/monocypher/monocypher-ed25519.h"
#include <string.h>

/* the public half of the owner's key (made 12-30-2026; the secret half is only with the owner). The second place is for the next key, so that a release signed with
 * the old one can bring it; empty = no key there */
static const char *const k_keys[2] = {"RWQOtQo6JvK4UfGKSZnYW83OtZx8g9a3T0SHIdo4MVLfcsY60gYfdQdq", ""};

enum { KEY = 2 + 8 + 32, SIG = 2 + 8 + 64 };  /* "Ed", the key's number, the key; "ED", the key's number, the signature */
static int letter(char c) { return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1; }
static int base64(const char *s, size_t n, uint8_t *out, size_t want) {  /* exactly `want` bytes, one way of writing them only */
    if (n != (want + 2) / 3 * 4) return 0;
    const size_t pad = (3 - want % 3) % 3;
    for (size_t i = 0, o = 0; i < n; i += 4) {
        uint32_t v = 0;
        const int last = i + 4 == n;
        for (size_t k = 0; k < 4; k++) {
            const int is_pad = last && k >= 4 - pad, d = is_pad ? 0 : letter(s[i + k]);
            if (d < 0 || (is_pad && s[i + k] != '=')) return 0;
            v = v << 6 | (uint32_t)d;
        }
        const size_t take = last ? 3 - pad : 3;
        for (size_t k = 0; k < 3; k++) if (k < take) out[o++] = (uint8_t)(v >> (16 - 8 * k)); else if (v >> (16 - 8 * k) & 255) return 0;
    }
    return 1;
}
typedef struct { const char *s; size_t n; } line_t;
static int line(const char **p, const char *end, line_t *l) {
    if (*p >= end) return 0;
    const char *e = memchr(*p, '\n', (size_t)(end - *p));
    if (!e) e = end;
    l->s = *p; l->n = (size_t)(e - *p);
    if (l->n && l->s[l->n - 1] == '\r') l->n--;
    *p = e < end ? e + 1 : end;
    return 1;
}
static int begins(const line_t *l, const char *w) { const size_t k = strlen(w); return l->n >= k && !memcmp(l->s, w, k); }
int update_sig_check(const char *key, const uint8_t *text, size_t n, const char *sig, size_t sig_n) {
    static const char trusted[] = "trusted comment: ";
    const char *p = sig, *end = sig + sig_n;
    uint8_t k[KEY], s[SIG], all[64], hash[64], over[64 + 1024];
    line_t l[4];
    if (sig_n > 4096 || !base64(key, strlen(key), k, KEY) || memcmp(k, "Ed", 2)) return 0;
    for (int i = 0; i < 4; i++) if (!line(&p, end, &l[i])) return 0;
    if (p != end || !begins(&l[0], "untrusted comment: ") || !begins(&l[2], trusted)) return 0;
    if (!base64(l[1].s, l[1].n, s, SIG) || memcmp(s, "ED", 2) || memcmp(s + 2, k + 2, 8) || !base64(l[3].s, l[3].n, all, 64)) return 0;
    crypto_blake2b(hash, 64, text, n);
    if (crypto_ed25519_check(s + 10, k + 10, hash, 64)) return 0;
    const size_t c = l[2].n - (sizeof trusted - 1);  /* the second signature: over the first one and the trusted comment */
    if (c > sizeof over - 64) return 0;
    memcpy(over, s + 10, 64); memcpy(over + 64, l[2].s + sizeof trusted - 1, c);
    return !crypto_ed25519_check(all, k + 10, over, 64 + c);
}
static const char *test_key(void) { return test_getenv("FFD_UPDATE_TEST_KEY"); }  /* the round's own key, with the local server; not in a release */
int update_sig_ready(void) { const char *t = test_key(); return t ? strcmp(t, "none") != 0 : k_keys[0][0] || k_keys[1][0]; }  /* TEST: "none" = a build without a key */
int update_sig_ok(const uint8_t *text, size_t n, const char *sig, size_t sig_n) {
    const char *t = test_key();
    if (t && update_sig_check(t, text, n, sig, sig_n)) return 1;
    for (int i = 0; i < 2; i++) if (k_keys[i][0] && update_sig_check(k_keys[i], text, n, sig, sig_n)) return 1;
    return 0;
}
