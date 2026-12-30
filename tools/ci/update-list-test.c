/* GitHub's list of releases and SHA256SUMS as the update reads them (src/host/update_list.c): right ones, wrong ones, cut off at every byte, and bytes
 * changed at random. No network. tools/ci/host-checks.sh builds and runs it */
#include "../../src/host/update_list.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int n, bad;
static void is(int ok, const char *what) { n++; if (!ok) { bad++; printf("FAILED: %s\n", what); } }
#define P "FFDimensions-linux-x64-v%s.tar.gz"
#define A(x) "{\"url\":\"https://api.github.com/x/1\",\"name\":\"" x "\",\"uploader\":{\"login\":\"x\",\"name\":\"SHA256SUMS\"},\"size\":12,\"label\":null}"
#define PK(v) A("FFDimensions-linux-x64-v" v ".tar.gz")
#define R(tag, draft, assets) "{\"html_url\":\"https://github.com/x\",\"id\":1.5e+3,\"tag_name\":\"" tag "\",\"name\":\"FF \\u2665 \\\"x\\\"\",\"draft\":" draft ",\"prerelease\":true,\"assets\":[" assets "],\"body\":\"New:\\r\\n- a \\\\ b\"}"
static int newest(const char *json, const char *own, update_release_t *r) {  /* in a block of exactly that size: reading past it is seen by the memory checker */
    size_t len = strlen(json); char *b = malloc(len + !len); memcpy(b, json, len);
    int k = update_list_newest(b, len, own, P, r);
    free(b); return k;
}
static void find(const char *what, const char *json, const char *own, int want, const char *version) {
    update_release_t r; char t[200];
    int k = newest(json, own, &r);
    snprintf(t, sizeof t, "%s: %d '%s', expected %d '%s'", what, k, r.version, want, version); is(k == want && !strcmp(r.version, version), t);
}
static int sum(const char *list, const char *name, char hex[65]) { size_t len = strlen(list); char *b = malloc(len + !len); memcpy(b, list, len); int k = update_list_sum(b, len, name, hex); free(b); return k; }
int main(void) {
    static const char full[] = "[" R("v0.9.5.1", "false", PK("0.9.5.1")) ", \n" R("v0.9.7", "false", PK("0.9.7") "," A("SHA256SUMS") "," A("SHA256SUMS.minisig") "," A("NOTES.txt")) "," R("v0.9.6", "false", PK("0.9.6")) "]\n";
    update_release_t r;
    find("the highest, wherever it stands", full, "0.9.5.1", 1, "0.9.7");
    is(newest(full, "0.9.5.1", &r) == 1 && r.size == 12 && r.package && r.sums && r.signature && r.notes, "the four files of the release");
    find("ours is the highest", full, "0.9.7", 0, ""); find("ours is above all", full, "0.10.0", 0, ""); find("between", full, "0.9.6.1", 1, "0.9.7"); find("our own number is none", full, "dev", 0, "");
    find("an empty list", "[]", "0.9.6", 0, ""); find("an empty list with space", " \n[ ] ", "0.9.6", 0, "");
    is(newest("[" R("v0.9.7", "false", PK("0.9.7")) "]", "0.9.6", &r) == 1 && !r.sums && !r.signature && !r.notes, "a release without a signature");
    find("no package", "[" R("v0.9.7", "false", A("SHA256SUMS")) "]", "0.9.6", 0, ""); find("no files", "[" R("v0.9.7", "false", "") "]", "0.9.6", 0, ""); find("another version's package", "[" R("v0.9.8", "false", PK("0.9.7")) "]", "0.9.6", 0, "");
    find("another system's package", "[" R("v0.9.7", "false", A("FFDimensions-windows-x64-v0.9.7.zip")) "]", "0.9.6", 0, "");
    find("the name with more behind it", "[" R("v0.9.7", "false", A("FFDimensions-linux-x64-v0.9.7.tar.gz.sig")) "]", "0.9.6", 0, "");
    find("a draft", "[" R("v0.9.9", "true", PK("0.9.9")) "," R("v0.9.7", "false", PK("0.9.7")) "]", "0.9.6", 1, "0.9.7");
    find("a suffix", "[" R("v0.9.9-beta", "false", PK("0.9.9")) "," R("v0.9.7", "false", PK("0.9.7")) "]", "0.9.6", 1, "0.9.7");
    find("draft not said", "[{\"tag_name\":\"v0.9.7\",\"assets\":[" PK("0.9.7") "]}]", "0.9.6", 0, ""); find("draft is no yes or no", "[{\"tag_name\":\"v0.9.7\",\"draft\":0,\"assets\":[" PK("0.9.7") "]}]", "0.9.6", 0, "");
    find("two tags in one", "[{\"tag_name\":\"v0.9.7\",\"tag_name\":\"v0.9.8\",\"draft\":false,\"assets\":[" PK("0.9.8") "]}]", "0.9.6", 0, "");
    find("two drafts in one", "[{\"tag_name\":\"v0.9.7\",\"draft\":true,\"draft\":false,\"assets\":[" PK("0.9.7") "]}]", "0.9.6", 0, "");
    find("a tag with an escape", "[" R("v0.9.\\u0037", "false", PK("0.9.7")) "]", "0.9.6", 0, ""); find("the tag inside something else", "[{\"author\":{\"tag_name\":\"v0.9.9\",\"draft\":false,\"assets\":[" PK("0.9.9") "]}}]", "0.9.6", 0, "");
    static const char *const odd[] = {"", " ", "<!DOCTYPE html><html></html>", "{\"message\":\"API rate limit exceeded\"}", "null", "[", "[,]", "[{}", "[{},]", "[1]", "[\"x\"]", "[{\"a\"}]", "[{\"a\":}]", "[{\"a\":1,}]", "[{a:1}]", "[{\"a\":01}]", "[{\"a\":1.}]", "[{\"a\":+1}]",
        "[{\"a\":1e}]", "[{\"a\":-}]", "[{\"a\":tru}]", "[{\"a\":\"\n\"}]", "[{\"a\":\"\\x\"}]", "[{\"a\":\"\\u12g4\"}]", "[{\"a\":[1,]}]", "[{\"a\":[1 2]}]", "[{}] x", "[{}][]", "[{\"assets\":[1]}]", "[{\"assets\":[{\"name\":\"x\"]}]", "\xef\xbb\xbf[]"};
    for (size_t i = 0; i < sizeof odd / sizeof *odd; i++) find(odd[i], odd[i], "0.9.6", -1, "");
#define SZ(s) "[{\"tag_name\":\"v0.9.7\",\"draft\":false,\"assets\":[{\"name\":\"FFDimensions-linux-x64-v0.9.7.tar.gz\"" s "}]}]"
    is(newest(SZ(",\"size\":32303841"), "0.9.6", &r) == 1 && r.size == 32303841, "the package's size");
    find("no size", SZ(""), "0.9.6", 0, ""); find("size 0", SZ(",\"size\":0"), "0.9.6", 0, ""); find("a size below 0", SZ(",\"size\":-5"), "0.9.6", 0, ""); find("half a byte", SZ(",\"size\":5.5"), "0.9.6", 0, ""); find("a size as text", SZ(",\"size\":\"5\""), "0.9.6", 0, "");
    find("a size as a list", SZ(",\"size\":[5]"), "0.9.6", 0, ""); find("a size of 13 digits", SZ(",\"size\":1000000000000"), "0.9.6", 0, ""); find("two sizes", SZ(",\"size\":5,\"size\":6"), "0.9.6", 0, ""); find("two names", SZ(",\"size\":5,\"name\":\"FFDimensions-linux-x64-v0.9.7.tar.gz\""), "0.9.6", 0, "");
    find("an empty release", "[{}]", "0.9.6", 0, "");
    { static char deep[70000] = "[{\"a\":"; size_t at = 6; for (int i = 0; i < 30000; i++) deep[at++] = '['; for (int i = 0; i < 30000; i++) deep[at++] = ']'; strcpy(deep + at, "}]"); find("30,000 brackets deep", deep, "0.9.6", -1, ""); }
    { char *many = malloc(300000); size_t at = (size_t)sprintf(many, "[{\"tag_name\":\"v0.9.7\",\"draft\":false,\"assets\":["); for (int i = 0; i < 2000; i++) at += (size_t)sprintf(many + at, "%s{\"name\":\"file-%d\"}", i ? "," : "", i); strcpy(many + at, "]}]"); find("2,000 files in one release", many, "0.9.6", 0, ""); free(many); }
    { static char cut[sizeof full]; int wrong = 0; const size_t end = strlen(full) - 1; for (size_t k = 0; k < end; k++) { memcpy(cut, full, k); cut[k] = 0; if (newest(cut, "0.9.5.1", &r) != -1 || r.version[0]) wrong++; } is(!wrong, "cut off at every byte: never a version"); }
    { static char m[sizeof full]; unsigned x = 7; int wrong = 0; for (int k = 0; k < 200000; k++) { memcpy(m, full, sizeof full); for (int c = 1 + k % 3; c--;) { x = x * 1103515245u + 12345u; m[(x >> 8) % (sizeof full - 1)] = (char)(1 + (x >> 20) % 255); }
        int f = newest(m, "0.9.5.1", &r); if (f == 1 ? !update_ver_newer(r.version, "0.9.5.1") || !r.package : r.version[0] != 0) wrong++; } is(!wrong, "200,000 times one to three bytes changed: only whole versions above ours"); }

#define H1 "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
#define H2 "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"
    static const char list[] = H1 "  a.zip\n" H2 " *b.tar.gz\n" H1 "  NOTES.txt\n";
    char h[65];
    is(sum(list, "a.zip", h) && !strcmp(h, H1), "the first line"); is(sum(list, "b.tar.gz", h) && !strcmp(h, H2), "a line with a star"); is(sum(list, "NOTES.txt", h) && !strcmp(h, H1), "the last line");
    is(sum(H2 "  a.zip", "a.zip", h) && !strcmp(h, H2), "no line end"); is(sum(H2 "  a.zip\r\n" H1 "  b\r\n", "a.zip", h) && !strcmp(h, H2), "Windows' line ends"); is(sum(H2 "  a b.zip\n", "a b.zip", h), "a name with a space");
    static const char *const none[][2] = {{list, "a.zi"}, {list, "a.zip2"}, {list, ".zip"}, {list, "b.tar.gz\n"}, {list, ""}, {list, "c"}, {"", "a.zip"}, {H1 "  a.zip\n" H2 "  a.zip\n", "a.zip"}, {H1 "  a.zip\n" H1 "  a.zip\n", "a.zip"},
        {H1 "  a.zip\n<html>\n", "a.zip"}, {H1 " a.zip\n", "a.zip"}, {H1 "  ./a.zip\n", "a.zip"}, {"BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD  a.zip\n", "a.zip"}, {"a7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad  a.zip\n", "a.zip"},
        {"0" H1 "  a.zip\n", "a.zip"}, {H1, "a.zip"}, {H1 "  ", "a.zip"}, {H1 H2, "a.zip"}, {H1 "\ta.zip\n", "a.zip"}};
    for (size_t i = 0; i < sizeof none / sizeof *none; i++) { char t[60]; snprintf(t, sizeof t, "a list without the file, or an odd one (%d)", (int)i); is(!sum(none[i][0], none[i][1], h) && !h[0], t); }
    printf("%d checks, %d wrong\n", n, bad);
    return bad != 0;
}
