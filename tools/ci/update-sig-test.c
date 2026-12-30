/* The update's signature check (src/host/update_sig.c) and the library under it: the published values of RFC 8032 (Ed25519) and RFC 7693 (BLAKE2b), then a
 * whole .minisig file made here with a key that is no secret, right and wrong in every way. tools/ci/host-checks.sh builds and runs it, with test hooks and without */
#include "../../src/host/update_sig.h"
#include "../../src/runtime/testhooks.h"
#include "../../src/third_party/monocypher/monocypher-ed25519.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int n, bad;
static void is(int ok, const char *what) { n++; if (!ok) { bad++; printf("FAILED: %s\n", what); } }
static size_t hex(const char *h, uint8_t *o) { size_t k = 0; for (; h[0] && h[1]; h += 2) { unsigned v; sscanf(h, "%2x", &v); o[k++] = (uint8_t)v; } return k; }
static void b64(const uint8_t *d, size_t len, char *o) {
    static const char a[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (size_t i = 0; i < len; i += 3) { const uint32_t v = (uint32_t)d[i] << 16 | (i + 1 < len ? (uint32_t)d[i + 1] << 8 : 0) | (i + 2 < len ? d[i + 2] : 0); *o++ = a[v >> 18]; *o++ = a[v >> 12 & 63]; *o++ = i + 1 < len ? a[v >> 6 & 63] : '='; *o++ = i + 2 < len ? a[v & 63] : '='; }
    *o = 0;
}
static const uint8_t k_text[] = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad  FFDimensions-linux-x64-v0.9.7.tar.gz\n";
enum { TEXT = sizeof k_text - 1 };
static char g_key[60], g_file[600];
/* what minisign writes; alg "ED" = over the text's BLAKE2b, "Ed" = the old way, over the text itself */
static void make(uint8_t seed_byte, const char *alg, const char *number, const char *comment) {
    uint8_t seed[32], sk[64], pk[32], k[42], s[74], h[64], over[2000], all[64]; char a[120], b[100];
    memset(seed, seed_byte, 32); crypto_ed25519_key_pair(sk, pk, seed);
    memcpy(k, "Ed12345678", 10); memcpy(k + 10, pk, 32); b64(k, 42, g_key);
    memcpy(s, alg, 2); memcpy(s + 2, number, 8); crypto_blake2b(h, 64, k_text, TEXT);
    if (!strcmp(alg, "Ed")) crypto_ed25519_sign(s + 10, sk, k_text, TEXT); else crypto_ed25519_sign(s + 10, sk, h, 64);
    memcpy(over, s + 10, 64); memcpy(over + 64, comment, strlen(comment)); crypto_ed25519_sign(all, sk, over, 64 + strlen(comment));
    b64(s, 74, a); b64(all, 64, b);
    snprintf(g_file, sizeof g_file, "untrusted comment: signature from FFDimensions\n%s\ntrusted comment: %s\n%s\n", a, comment, b);
}
static int check(const char *key, const uint8_t *text, size_t len, const char *file, size_t file_n) {  /* in blocks of exactly that size, for the memory checker */
    uint8_t *t = malloc(len + !len); char *f = malloc(file_n + !file_n); memcpy(t, text, len); memcpy(f, file, file_n);
    const int r = update_sig_check(key, t, len, f, file_n); free(t); free(f); return r;
}
#define OK(file) check(key, k_text, TEXT, file, strlen(file))
int main(void) {
    static const struct { const char *pk, *msg, *sig; } rfc[] = {
        {"d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "", "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"},
        {"3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", "72", "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00"},
        {"fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025", "af82", "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a"}};
    static const uint8_t order[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14, [31] = 0x10};
    for (int i = 0; i < 3; i++) {
        uint8_t pk[32], m[8] = {0}, s[64]; hex(rfc[i].pk, pk); const size_t len = hex(rfc[i].msg, m); hex(rfc[i].sig, s);
        is(!crypto_ed25519_check(s, pk, m, len), "a published signature (RFC 8032, 7.1)");
        int let = 0;
        for (int b = 0; b < 512; b++) { s[b / 8] ^= (uint8_t)(1 << b % 8); let += !crypto_ed25519_check(s, pk, m, len); s[b / 8] ^= (uint8_t)(1 << b % 8); }
        is(!let, "one bit of the signature changed, each of the 512");
        for (int b = let = 0; b < 256; b++) { pk[b / 8] ^= (uint8_t)(1 << b % 8); let += !crypto_ed25519_check(s, pk, m, len); pk[b / 8] ^= (uint8_t)(1 << b % 8); }
        is(!let, "one bit of the key changed, each of the 256");
        for (size_t b = let = 0; b < len * 8; b++) { m[b / 8] ^= (uint8_t)(1 << b % 8); let += !crypto_ed25519_check(s, pk, m, len); m[b / 8] ^= (uint8_t)(1 << b % 8); }
        is(!let && crypto_ed25519_check(s, pk, m, len + 1), "the text changed, or one byte longer");
        unsigned carry = 0; for (int b = 0; b < 32; b++) { carry += s[32 + b] + order[b]; s[32 + b] = (uint8_t)carry; carry >>= 8; }
        is(!carry && crypto_ed25519_check(s, pk, m, len), "the same signature written with a larger number");
    }
    { uint8_t h[64], w[64]; hex("ba80a53f981c4d0d6a2797b69f12f6e94c212f14685ac4b74b12bb6fdbffa2d17d87c5392aab792dc252d5de4533cc9518d38aa8dbf1925ab92386edd4009923", w); crypto_blake2b(h, 64, (const uint8_t *)"abc", 3); is(!memcmp(h, w, 64), "BLAKE2b of abc (RFC 7693, appendix A)"); }

    char key[60], good[600], f[700];
    make(7, "ED", "12345678", "FFDimensions 0.9.7"); strcpy(key, g_key); strcpy(good, g_file);
    const size_t len = strlen(good), c0 = (size_t)(strchr(good, '\n') - good), l2 = (size_t)(strstr(good, "trusted comment: F") - good);
    is(OK(good), "a right file"); memcpy(f, good, len); f[len - 1] = 0; is(OK(f), "without the last line end");
    { char *o = f; for (const char *p = good; *p; p++) { if (*p == '\n') *o++ = '\r'; *o++ = *p; } *o = 0; is(OK(f), "Windows' line ends"); }
    { int let = 0; for (size_t i = 0; i < TEXT * 8; i++) { uint8_t t[TEXT]; memcpy(t, k_text, TEXT); t[i / 8] ^= (uint8_t)(1 << i % 8); let += check(key, t, TEXT, good, len); } is(!let, "one bit of the text changed, each of them"); }
    is(!check(key, k_text, TEXT - 1, good, len) && !check(key, k_text, TEXT + 1, good, len) && !check(key, k_text, 0, good, len), "the text shorter, longer, empty");
    { int let = 0, dead = 0; for (size_t i = 0; i < len; i++) for (int v = 1; v < 256; v++) { memcpy(f, good, len + 1); f[i] = (char)(f[i] ^ v); const int r = check(key, k_text, TEXT, f, len);
          if (i >= 19 && i < c0) { if (!r && f[i] != '\n' && f[i] != '\r') dead++; } else if (i != len - 1 && r) let++; } is(!let, "any byte of the file changed to any other (but the untrusted comment)"); is(!dead, "the untrusted comment may say anything"); }
    { int let = 0; for (size_t i = 0; i < len - 1; i++) let += check(key, k_text, TEXT, good, i); is(!let, "the file cut off at every byte"); }
    snprintf(f, sizeof f, "%s\n", good); is(!OK(f), "an empty line behind it"); snprintf(f, sizeof f, "%sx\n", good); is(!OK(f), "something behind it"); snprintf(f, sizeof f, "\n%s", good); is(!OK(f), "an empty line before it");
    is(!check(key, k_text, TEXT, "", 0) && !OK("<html></html>"), "empty, a page");
    { char big[6000]; memset(big, 'x', sizeof big); memcpy(big, "untrusted comment: ", 19); memcpy(big + 4000, good + c0, len - c0); is(!check(key, k_text, TEXT, big, 4000 + len - c0), "a file of more than 4 KB"); }
    { char big[1200]; memset(big, 'c', sizeof big); big[1024] = 0; char file[1800], a[120]; uint8_t seed[32], sk[64], pk[32], s[64], over[1300], all[64]; memset(seed, 7, 32); crypto_ed25519_key_pair(sk, pk, seed);
      for (int more = 0; more < 2; more++) { big[1024] = more ? 'c' : 0; big[1025] = 0; uint8_t h[64]; crypto_blake2b(h, 64, k_text, TEXT); crypto_ed25519_sign(s, sk, h, 64); memcpy(over, s, 64); memcpy(over + 64, big, strlen(big)); crypto_ed25519_sign(all, sk, over, 64 + strlen(big)); b64(all, 64, a);
          snprintf(file, sizeof file, "%.*strusted comment: %s\n%s\n", (int)l2, good, big, a); is(OK(file) == !more, "a trusted comment of 1,024 letters fits, one more does not"); } }
    make(7, "Ed", "12345678", "FFDimensions 0.9.7"); is(!OK(g_file), "the old kind (over the text itself): never made by us");
    make(7, "ED", "12345679", "FFDimensions 0.9.7"); is(!OK(g_file), "another key's number"); make(8, "ED", "12345678", "FFDimensions 0.9.7"); is(!OK(g_file) && check(g_key, k_text, TEXT, g_file, strlen(g_file)), "another key with the same number");
    { char k2[60]; int let = 0; for (int i = 0; i < 56; i++) for (int v = 1; v < 128; v++) { strcpy(k2, key); k2[i] = (char)(k2[i] ^ v); if (k2[i]) let += check(k2, k_text, TEXT, good, len); } is(!let, "any letter of the key changed"); }
    is(!check("", k_text, TEXT, good, len) && !check("RWQ", k_text, TEXT, good, len), "no key, half a key");

    /* the program's own way in: with test hooks the round's key from the environment, without them never */
    unsetenv("FFD_UPDATE_TEST_KEY"); const int ready = update_sig_ready(); is(!update_sig_ok(k_text, TEXT, good, len), "a key that is not ours");
    setenv("FFD_UPDATE_TEST_KEY", key, 1); is(update_sig_ok(k_text, TEXT, good, len) == FFD_TEST_HOOKS && update_sig_ready() == (FFD_TEST_HOOKS || ready), "the test key: only in builds with test hooks");
    setenv("FFD_UPDATE_TEST_KEY", "", 1); is(!update_sig_ok(k_text, TEXT, good, len), "an empty test key");
    printf("%d checks, %d wrong (test hooks %d, a key of ours: %s)\n", n, bad, FFD_TEST_HOOKS, ready ? "yes" : "not yet");
    return bad != 0;
}
