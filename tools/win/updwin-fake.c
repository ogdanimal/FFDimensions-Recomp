/* A stand-in for ffd.exe, for tools/win/updwin-test.py: the real update_win.c and update_zip.c, and a "game" that does what ffd-<version>\behave.txt says.
 * Built twice, with OWN="0.9.6" and OWN="0.9.7". FAKE_ZIP: update from that file (only the older one, only when it isn't just back). FAKE_LOG: what happened */
#include "../../src/host/update_win.c"
#include "../../src/host/update_zip.c"
#include "../../src/host/update_name.c"
#include "../../src/host/update_ver.c"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "../../src/third_party/stb/stb_image.h"

int hidewin_on(void) { return 1; }
static void tell(const char *f, ...);
int hidewin_kept(const char *w) { tell("%s", w); return 1; }  /* "a message box": the only one of update_win.c */
void update_need(int64_t bytes) { (void)bytes; }
void update_left(const char *names) { (void)names; }
void winlog_end(void **o) { o[0] = GetStdHandle(STD_OUTPUT_HANDLE); o[1] = GetStdHandle(STD_ERROR_HANDLE); }
void datadir_unlock(void) {}

static void tell(const char *f, ...) {
    va_list a;
    char t[300];
    const char *p = getenv("FAKE_LOG");
    va_start(a, f); vsnprintf(t, sizeof t, f, a); va_end(a);
    FILE *o = p ? fopen(p, "ab") : NULL;
    if (o) { fprintf(o, "%s %s\n", update_ver_own(), t); fclose(o); }
}
static uint8_t *whole(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); rewind(f);
    uint8_t *d = malloc(*n + 1);
    if (fread(d, 1, *n, f) != *n) *n = 0;
    fclose(f);
    return d;
}
/* a launcher's update that puts file after file over the old ones and never clears away (Quiver Launcher's `merge`, by its rules, read 12-30): folder by folder in the drive's
 * order; renamed, else copied; the first file that can't be replaced ends it all. `g_left`: files until it is cut off */
static int g_left, g_renamed, g_copied;
static int merge(const wchar_t *from, const wchar_t *to) {
    wchar_t a[P], b[P];
    WIN32_FIND_DATAW f;
    CreateDirectoryW(to, NULL);
    swprintf(a, P, L"%ls\\*", from);
    HANDLE h = FindFirstFileW(a, &f);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int ok = 1;
    do {
        if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
        swprintf(a, P, L"%ls\\%ls", from, f.cFileName); swprintf(b, P, L"%ls\\%ls", to, f.cFileName);
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { ok = merge(a, b); continue; }
        if (g_left-- == 0) ok = 0;
        else if (MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING)) g_renamed++;
        else {  /* Rust's rename: a second way that also replaces a file somebody has open */
            const DWORD n = (DWORD)(wcslen(b) * sizeof *b);
            FILE_RENAME_INFO *i = calloc(1, sizeof *i + n);
            HANDLE o = CreateFileW(a, DELETE | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
            i->Flags = 1 | 2;  /* replace, POSIX */
            i->FileNameLength = n; memcpy(i->FileName, b, n);
            const int moved = o != INVALID_HANDLE_VALUE && SetFileInformationByHandle(o, (FILE_INFO_BY_HANDLE_CLASS)22 /* FileRenameInfoEx */, i, (DWORD)sizeof *i + n);
            if (o != INVALID_HANDLE_VALUE) CloseHandle(o);
            free(i);
            if (moved) g_renamed++;
            else if (CopyFileW(a, b, FALSE)) g_copied++;
            else { tell("merge stops at %ls, error %lu", f.cFileName, GetLastError()); ok = 0; }
        }
    } while (ok && FindNextFileW(h, &f));
    FindClose(h);
    return ok;
}
static atom_i64 g_done;
int main(int argc, char **argv) {
    char how[40] = "lives";
    wchar_t p[P];
    char went[24];
    if (argc > 1 && !strcmp(argv[1], "--update-check")) {
        init();
        char *b = slurp(at(p, L"ffd-%hs\\behave.txt", update_ver_own()));
        if (b && !strncmp(b, "badcheck", 8)) return 5;
        if (b && !strncmp(b, "hangcheck", 9)) Sleep(60000);
        if (there(at(p, L"ffd-%hs\\ffd113.dll", update_ver_own())) && !update_sys_check()) return 1;
        return argc > 2 && !strcmp(argv[2], update_ver_own()) ? UPDATE_CHECK_GOOD : 1;
    }
    if (argc > 4 && !strcmp(argv[1], "--merge")) {
        wchar_t to[P];
        swprintf(p, P, L"%hs", argv[2]); swprintf(to, P, L"%hs", argv[3]);
        g_left = atoi(argv[4]);
        return merge(p, to) ? 0 : 7;
    }
    const int r = update_sys_boot(went);
    if (r != -1) { tell("guard ends %d", r); return r; }
    tell(went[0] ? "runs, went back" : "runs");
    if (went[0] && strcmp(went, "0.9.7")) { tell("went back from %s", went); return 45; }
    if (getenv("FAKE_LOOK")) tell("can %d", (int)update_sys_can(1000));  /* (the core's look runs before the title) */
    if (getenv("FAKE_NOTHING")) { const int k = update_sys_swap(); tell("swap %d, lock %s", k, there(at(p, L"ffd-update.lock")) ? "held" : "free"); return 0; }
    const char *zip = getenv("FAKE_ZIP");
    if (getenv("FAKE_LATE")) Sleep((DWORD)atoi(getenv("FAKE_LATE")));  /* it has been running for a while */
    if (zip && !went[0] && !strcmp(update_ver_own(), "0.9.6")) {
        size_t n = 0;
        atom_int stop = 0;
        uint8_t *d = whole(zip, &n);
        update_why_t w = getenv("FAKE_NOCAN") ? UPDATE_FINE : update_sys_can((int64_t)n);
        if (w != UPDATE_FINE) { tell("can %d", (int)w); return 40; }
        /* a Cancel in the middle of the unpacking: the count of the written bytes itself is the stop, so it comes with the first piece, however busy the PC is */
        w = update_sys_unpack(d, n, "0.9.7", getenv("FAKE_CANCEL") ? (const atom_int *)&g_done : &stop, &g_done);
        if (w != UPDATE_FINE) { tell("unpack %d", (int)w); return 41; }
        if (g_done != (int64_t)n) { tell("progress ends at %lld of %lld", (long long)g_done, (long long)n); return 44; }
        w = getenv("FAKE_NOTRY") ? UPDATE_FINE : update_sys_try(&stop);
        if (w != UPDATE_FINE) { tell("try %d", (int)w); update_sys_drop(); return 42; }
        const int k = update_sys_swap();
        if (k < 0) tell("stays %d", UPDATE_STAYS(0) - k);  /* (the core says so and opens it again) */
        return k < 0 ? 46 : k;
    }
    char *b = slurp(at(p, L"ffd-%hs\\behave.txt", update_ver_own()));
    if (b) sscanf(b, "%39s", how);
    if (getenv("FAKE_HOW")) snprintf(how, sizeof how, "%s", getenv("FAKE_HOW"));
    if (!strcmp(how, "refused")) { update_sys_closing(); return 1; }  /* the core's answer to "already open" */
    if (!strcmp(how, "crash")) TerminateProcess(GetCurrentProcess(), 0xC0000005);
    if (!strcmp(how, "exit3")) return 3;
    if (!strcmp(how, "closing")) { update_sys_closing(); return 0; }
    if (!strcmp(how, "wait")) { Sleep(3000); return 0; }  /* no word yet: the test ends it */
    if (getenv("FAKE_BLOCK") && !strcmp(update_ver_own(), "0.9.7")) {  /* the note can't be written at the first word */
        note_t a;
        CreateDirectoryW(at(p, L"ffd-update.tmp"), NULL);
        update_sys_lives();
        if (note_read(&a) && a.step == SWAP) tell("block works");
        RemoveDirectoryW(at(p, L"ffd-update.tmp"));
    }
    update_sys_lives();
    if (!strcmp(how, "later")) { tell("lived"); TerminateProcess(GetCurrentProcess(), 0xC0000005); }  /* a crash hours later is no failed update */
    if (getenv("FAKE_HOLDS")) { swprintf(p, P, L"%ls%hs", g_dir, getenv("FAKE_HOLDS")); CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL); }  /* as a loaded DLL is held */
    if (getenv("FAKE_STAY")) Sleep((DWORD)atoi(getenv("FAKE_STAY")));
    tell("lived");
    return 0;
}
