/* The names an update may write (update_name_ok) and the Linux package's unpacker (src/host/update_tar.c), with right and nasty archives made here.
 * update-tar-test DIR: DIR is an empty folder it may use. tools/ci/host-checks.sh builds and runs it. With FILE TOP behind it: unpacks a real package to DIR/real */
#include "../../src/host/update_tar.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#include <signal.h>
#include <zlib.h>  /* to pack; the unpacker has stb's inflate */
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../src/third_party/stb/stb_image.h"
static int n, bad;
static void is(int ok, const char *what) { n++; if (!ok) { bad++; printf("FAILED: %s\n", what); } }
static uint8_t g_tar[4 << 20]; static size_t g_len;
static char g_dir[600], g_new[640];
static void sum(uint8_t *h) { unsigned s = 0; memset(h + 148, ' ', 8); for (int i = 0; i < 512; i++) s += h[i]; snprintf((char *)h + 148, 8, "%06o", s); h[155] = ' '; }
static uint8_t *head(const char *name, char type, size_t size, int mode) {
    uint8_t *h = g_tar + g_len; memset(h, 0, 512);
    memcpy(h, name, strlen(name) < 100 ? strlen(name) : 100); snprintf((char *)h + 100, 8, "%07o", mode); memcpy(h + 108, "0000000\0" "0000000", 15);
    snprintf((char *)h + 124, 12, "%011lo", (unsigned long)size); memcpy(h + 136, "15314775263", 11); h[156] = (uint8_t)type; memcpy(h + 257, "ustar  ", 7); sum(h); g_len += 512; return h;
}
static void add(const char *name, const char *text) { const size_t k = strlen(text); head(name, '0', k, 0644); memset(g_tar + g_len, 0, (k + 511) / 512 * 512); memcpy(g_tar + g_len, text, k); g_len += (k + 511) / 512 * 512; }
static void end(void) { memset(g_tar + g_len, 0, 10240); g_len = (g_len + 1024 + 10239) / 10240 * 10240; }
static uint8_t *pack(size_t *out) {
    z_stream z = {0}; size_t cap = g_len + g_len / 100 + 1000; uint8_t *o = malloc(cap);
    deflateInit2(&z, 6, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY); z.next_in = g_tar; z.avail_in = (uInt)g_len; z.next_out = o; z.avail_out = (uInt)cap; deflate(&z, Z_FINISH); *out = z.total_out; deflateEnd(&z);
    return realloc(o, *out);
}
static int exists(const char *p) { struct stat s; return !lstat(p, &s); }
static int count(const char *p) { DIR *d = opendir(p); int k = 0; if (!d) return -1; for (struct dirent *e; (e = readdir(d));) k += strcmp(e->d_name, ".") && strcmp(e->d_name, ".."); closedir(d); return k; }
static volatile int g_stop; static volatile int64_t g_done;
static int run_raw(const char *what, const uint8_t *gz, size_t len, int want) {
    char t[300]; const int before = count(g_dir);
    const int r = update_tar_unpack(gz, len, "T", g_new, &g_stop, &g_done);
    snprintf(t, sizeof t, "%s: %d, expected %d", what, r, want); is(r == want, t);
    if (r != UPDATE_FINE) { snprintf(t, sizeof t, "%s: something was left behind", what); is(!exists(g_new) && count(g_dir) == before, t); }
    return r == UPDATE_FINE;
}
static int run(const char *what, int want) { size_t len; uint8_t *gz = pack(&len); const int ok = run_raw(what, gz, len, want); free(gz); return ok; }
static void begin(void) { g_len = 0; head("T/", '5', 0, 0755); }
static char *text(const char *name) { static char b[4096]; char p[900]; snprintf(p, sizeof p, "%s/%s", g_new, name); FILE *f = fopen(p, "rb"); if (!f) return strcpy(b, "(not there)"); b[fread(b, 1, sizeof b - 1, f)] = 0; fclose(f); return b; }
static int mode(const char *name) { char p[900]; struct stat s; snprintf(p, sizeof p, "%s/%s", g_new, name); return lstat(p, &s) ? -1 : (int)(s.st_mode & 0777); }
static void drop(const char *const *names) { char p[900]; for (; *names; names++) { snprintf(p, sizeof p, "%s/%s", g_new, *names); if (remove(p)) { printf("FAILED: not removed: %s\n", p); bad++; } } if (rmdir(g_new)) { printf("FAILED: more in it than expected\n"); bad++; } }
#define DROP(...) drop((const char *const[]){__VA_ARGS__, NULL})
/* one entry in an else right archive: it must be refused */
#define NASTY(what, ...) do { begin(); add("T/first.txt", "first"); __VA_ARGS__; end(); run(what, UPDATE_WRONG_FILE); } while (0)
int main(int c, char **v) {
    if (c < 2) return 2;
    umask(022); snprintf(g_dir, sizeof g_dir, "%s", v[1]); snprintf(g_new, sizeof g_new, "%s/new", g_dir);
    static const char *const good[] = {"ffd", "ffd.exe", "deps/fonts/NotoSans-Regular.ttf", "FFDimensions-linux-x64-v0.9.6", "a_b-c.d", "a..b", "0", "COMMON", "com10.txt", "console.txt", "CON1", "nul_"};
    static const char *const no[] = {"", "/", "/etc/passwd", "a/", "a//b", "..", ".", "../a", "a/..", "a/../b", "a/./b", "./a", ".hidden", "a/.b", "a.", "a./b", "a...", "-rf", "a/-x", "a b", "a\\b", "..\\a", "C:", "C:/a", "c:a", "a:b", "a\nb", "a\tb", "a*", "a?", "a|b", "a<b", "a\"b", "a'b", "a$b", "a%b", "a~1", "\xc3\xa4",
        "\xe2\x80\xae" "a", "con", "CON", "Nul.txt", "a/aux", "a/PRN.a.b", "com1", "LPT9.txt", "com0/a", "\x7f", "\x01"};
    for (size_t i = 0; i < sizeof good / sizeof *good; i++) { char t[100]; snprintf(t, sizeof t, "a right name: %s", good[i]); is(update_name_ok(good[i]), t); }
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) { char t[100]; snprintf(t, sizeof t, "a wrong name passes: %s", no[i]); is(!update_name_ok(no[i]), t); }
    { char l[260]; memset(l, 'a', 259); l[120] = 0; is(update_name_ok(l), "120 letters"); l[120] = 'a'; l[121] = 0; is(!update_name_ok(l) && !update_name_ok(NULL), "121 letters, no name"); }

    begin(); add("T/README.txt", "read me"); head("T/deps/", '5', 0, 0755); head("T/deps/fonts/", '5', 0, 0700); add("T/deps/fonts/a.ttf", "font"); head("T/empty", '0', 0, 0600); head("T/ffd", '0', 0, 04755); { char b[513]; memset(b, 'x', 512); b[512] = 0; add("T/block", b); } head("T/old", 0, 0, 0666); end();
    if (run("a right package", UPDATE_FINE)) {
        is(!strcmp(text("README.txt"), "read me") && !strcmp(text("deps/fonts/a.ttf"), "font") && !*text("empty") && strlen(text("block")) == 512, "what is in the files");
        is(mode("ffd") == 0755 && mode("README.txt") == 0644 && mode("empty") == 0644 && mode("old") == 0644 && mode("deps/fonts") == 0755, "programs may be started, nothing else is special"); size_t len; uint8_t *gz = pack(&len); is(g_done == (int64_t)len, "done counts all of it"); is(update_tar_unpack(gz, len, "T", g_new, &g_stop, &g_done) != UPDATE_FINE && !strcmp(text("README.txt"), "read me"), "the folder is there already: refused, and left as it is");
        is(update_tar_unpack(gz, len, "U", g_dir, &g_stop, &g_done) != UPDATE_FINE && exists(g_new), "the player's folder as the target: refused, and left as it is"); free(gz);
        DROP("README.txt", "deps/fonts/a.ttf", "deps/fonts", "deps", "empty", "ffd", "block", "old");
    }
    begin(); { uint8_t *h = head("file.txt", '0', 0, 0644); memcpy(h + 257, "ustar\0" "00", 8); memcpy(h + 345, "T/deps", 6); sum(h); } g_len -= 512; { uint8_t h[512]; memcpy(h, g_tar + g_len, 512); head("T/deps/", '5', 0, 0755); memcpy(g_tar + g_len, h, 512); g_len += 512; } end();
    if (run("a name in two parts", UPDATE_FINE)) DROP("deps/file.txt", "deps");
    NASTY("up and out", add("T/../out.txt", "x")); NASTY("up and out, deeper", add("T/a/../../out.txt", "x")); NASTY("a full path", add("/tmp/out.txt", "x")); NASTY("a full path behind the folder", add("T//tmp/out.txt", "x")); NASTY("another folder", add("U/out.txt", "x"));
    NASTY("no folder", add("out.txt", "x")); NASTY("a folder that only begins like ours", add("Tx/out.txt", "x")); NASTY("the folder's name as a file", add("T", "x")); NASTY("a file with a / at its end", add("T/a/", "x")); NASTY("up as a folder", head("T/../", '5', 0, 0755)); NASTY("up as a folder, twice", head("T/../../x/", '5', 0, 0755));
    NASTY("a link", { uint8_t *h = head("T/l", '2', 0, 0777); strcpy((char *)h + 157, "/etc/passwd"); sum(h); }); NASTY("a hard link", { uint8_t *h = head("T/l", '1', 0, 0644); strcpy((char *)h + 157, "T/first.txt"); sum(h); });
    NASTY("a link to a folder and a file through it", { uint8_t *h = head("T/l", '2', 0, 0777); strcpy((char *)h + 157, ".."); sum(h); add("T/l/out.txt", "x"); });
    { static const char kind[] = "34679xgLKSVMDAN"; for (const char *k = kind; *k; k++) { char t[60]; snprintf(t, sizeof t, "an entry of the kind %c", *k); NASTY(t, head("T/k", *k, 0, 0644)); } }
    NASTY("the same file twice", add("T/first.txt", "second")); NASTY("a file in a folder nobody named", add("T/x/a", "x")); NASTY("a file as a folder", add("T/first.txt/a", "x")); NASTY("the same folder twice", head("T/d/", '5', 0, 0755); head("T/d/", '5', 0, 0755)); NASTY("a folder over a file", head("T/first.txt/", '5', 0, 0755)); NASTY("a folder with bytes", head("T/d/", '5', 5, 0755));
    NASTY("a wrong sum", head("T/a", '0', 0, 0644)[0] = 'U'); NASTY("a size that is no number", { uint8_t *h = head("T/a", '0', 0, 0644); h[130] = 'x'; sum(h); }); NASTY("a size written the other way", { uint8_t *h = head("T/a", '0', 0, 0644); memset(h + 124, 0, 12); h[124] = 0x80; h[135] = 5; sum(h); }); NASTY("no size", { uint8_t *h = head("T/a", '0', 0, 0644); memset(h + 124, ' ', 12); sum(h); });
    NASTY("a file of 7 GB", head("T/a", '0', 0, 0644); { uint8_t *h = g_tar + g_len - 512; memcpy(h + 124, "77777777777", 11); sum(h); }); NASTY("no tar", { uint8_t *h = head("T/a", '0', 0, 0644); memcpy(h + 257, "xxxxx", 5); sum(h); }); NASTY("not zeros behind a file", add("T/a", "x"); g_tar[g_len - 1] = 1);
    NASTY("a file behind the end", memset(g_tar + g_len, 0, 1024); g_len += 1024; add("T/late", "x")); NASTY("one empty block, then a file", memset(g_tar + g_len, 0, 512); g_len += 512; add("T/late", "x"));
    begin(); add("T/a", "x"); run("no end", UPDATE_WRONG_FILE); begin(); add("T/a", "x"); memset(g_tar + g_len, 0, 512); g_len += 512; run("half an end", UPDATE_WRONG_FILE); begin(); end(); run("nothing in it", UPDATE_WRONG_FILE); g_len = 0; end(); run("only zeros", UPDATE_WRONG_FILE);
    begin(); add("T/a", "x"); end(); { size_t len; uint8_t *gz = pack(&len); gz[3] = 4; run_raw("a head with extra fields", gz, len, UPDATE_WRONG_FILE); gz[3] = 0; memset(gz + len - 4, 255, 4); run_raw("4 GB, it says", gz, len, UPDATE_WRONG_FILE); free(gz); }
    begin(); for (int i = 0; i < UPDATE_TAR_FILES + 5; i++) { char t[30]; snprintf(t, sizeof t, "T/f%d", i); head(t, '0', 0, 0644); } end(); run("too many files", UPDATE_WRONG_FILE);

    begin(); add("T/a", "one"); head("T/d/", '5', 0, 0755); add("T/d/b", "two"); end();
    { size_t len; uint8_t *gz = pack(&len); uint8_t *m = malloc(len + 1); int let = 0, left = 0;
      for (size_t i = 0; i < len; i++) { uint8_t *x = malloc(i + 1); memcpy(x, gz, i); let += update_tar_unpack(x, i, "T", g_new, &g_stop, &g_done) == UPDATE_FINE; left += exists(g_new); free(x); } is(!let && !left, "cut off at every byte: refused, nothing left");
      memcpy(m, gz, len); m[len] = 0; run_raw("one byte behind it", m, len + 1, UPDATE_WRONG_FILE); 
      int same = 0;  /* (some bits of packed data mean nothing, e.g. a code nobody uses: with one of those changed the archive is still the same) */
      let = left = 0;
      for (size_t i = 10 * 8; i < len * 8; i++) {
          memcpy(m, gz, len); m[i / 8] ^= (uint8_t)(1 << i % 8);
          if (update_tar_unpack(m, len, "T", g_new, &g_stop, &g_done) != UPDATE_FINE) { left += exists(g_new); continue; }
          if (!strcmp(text("a"), "one") && !strcmp(text("d/b"), "two")) same++; else let++;
          DROP("a", "d/b", "d");
      }
      is(!let && !left && same < (int)len, "one bit changed, each of them behind the head: refused and nothing left, or the very same files");
      g_stop = 1; run_raw("stopped", gz, len, UPDATE_BROKEN_OFF); g_stop = 0; free(m); free(gz); }
    run_raw("a page", (const uint8_t *)"<html></html>", 13, UPDATE_WRONG_FILE); run_raw("nothing", (const uint8_t *)"", 0, UPDATE_WRONG_FILE);
    { begin(); add("T/a", "one"); static char big[300001]; memset(big, 'b', 300000); add("T/b", big); end(); struct rlimit o, l = {100000, 100000}; getrlimit(RLIMIT_FSIZE, &o); l.rlim_max = o.rlim_max; signal(SIGXFSZ, SIG_IGN); setrlimit(RLIMIT_FSIZE, &l); run("the disk is full in the middle of a file", UPDATE_DISK); setrlimit(RLIMIT_FSIZE, &o); }
    if (geteuid()) { begin(); add("T/a", "one"); end(); chmod(g_dir, 0555); run("no right to write", UPDATE_NO_RIGHTS); chmod(g_dir, 0755); }
    is(count(g_dir) == 0, "the folder is as empty as before");
    if (c > 3) { FILE *f = fopen(v[2], "rb"); fseek(f, 0, SEEK_END); const size_t len = (size_t)ftell(f); rewind(f); uint8_t *gz = malloc(len); if (fread(gz, 1, len, f) != len) return 2; fclose(f); snprintf(g_new, sizeof g_new, "%s/real", g_dir); is(update_tar_unpack(gz, len, v[3], g_new, &g_stop, &g_done) == UPDATE_FINE, "the real package"); free(gz); }
    printf("%d checks, %d wrong\n", n, bad);
    return bad != 0;
}
