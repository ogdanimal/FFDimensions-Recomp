#!/usr/bin/env python3
"""The copy of the player's things before an update on Android (src/host/update_android.c), on this computer with made-up folders.
   update-copy-test.py JNI_INCLUDE SDL_INCLUDE     (a JDK's include folder with jni.h; SDL's include folder)"""
import errno, os, re, shutil, subprocess, sys, tempfile
JNI, SDL = sys.argv[1:3]
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '../..'))
T = tempfile.mkdtemp()
MAIN = '''#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
static const char *g_r, *g_a, *g_b;
/* FAIL="call place error nth": this call fails for `place` in the data folder: the nth time (the first is the counting, the second the copy), 0 = always. readdir fails after its first name */
static int fail(const char *call, const char *path) {
    static int seen;
    char c[20], w[200]; int e, nth;
    const char *f = getenv("FAIL");
    if (!f || sscanf(f, "%%19s %%199s %%d %%d", c, w, &e, &nth) != 4 || strcmp(c, call) || strncmp(path, g_r, strlen(g_r)) || strcmp(path + strlen(g_r) + 1, w)) return 0;
    if (++seen != nth && nth) return 0;
    printf("made to fail: %%s %%s\\n", call, w); errno = e; return 1;
}
static struct { DIR *d; char p[2000]; int n; } g_open[8];
static DIR *t_opendir(const char *p) { DIR *d = fail("opendir", p) ? NULL : opendir(p); for (int i = 0; d && i < 8; i++) if (!g_open[i].d) { g_open[i].d = d; g_open[i].n = 0; strcpy(g_open[i].p, p); break; } return d; }
static struct dirent *t_readdir(DIR *d) { for (int i = 0; i < 8; i++) if (g_open[i].d == d) { if (g_open[i].n++ == 3 && fail("readdir", g_open[i].p)) return NULL; } return readdir(d); }
static int t_closedir(DIR *d) { for (int i = 0; i < 8; i++) if (g_open[i].d == d) g_open[i].d = NULL; return closedir(d); }
static int t_stat(const char *p, struct stat *s) { return fail("stat", p) ? -1 : stat(p, s); }
static int t_mkdir(const char *p, mode_t m) { return fail("mkdir", p) ? -1 : mkdir(p, m); }
static int t_rename(const char *a, const char *b) { return fail("rename", a) ? -1 : rename(a, b); }
#define opendir t_opendir
#define readdir t_readdir
#define closedir t_closedir
#define stat(p, s) t_stat(p, s)
#define mkdir t_mkdir
#define rename t_rename
#include "%s/src/host/update_android.c"
const char *datadir_root(void) { return g_r; }
const char *datadir_settings_path(void) { static char p[1300]; snprintf(p, sizeof p, "%%s/settings.ini", g_r); return p; }
void datadir_paths(ffd_ver_t v, ffd_paths_t *p) { snprintf(p->saves, sizeof p->saves, "%%s/%%s", g_r, v == FFD_V120 ? g_a : g_b); }
void rt_log(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); }
const char *update_ver_own(void) { return "0.9.6"; }
int update_ver_ok(const char *v) { return v != 0; }
int update_ver_newer(const char *a, const char *b) { return a != b; }
long long datadir_free_bytes(const char *p) { (void)p; return getenv("ROOM") ? atoll(getenv("ROOM")) : -1; }
void update_need(int64_t n) { if (n) printf("needs %%lld\\n", (long long)n); }
void *SDL_GetAndroidJNIEnv(void) { return 0; }
void *SDL_GetAndroidActivity(void) { return 0; }
const char *SDL_GetAndroidInternalStoragePath(void) { return g_r; }
int main(int c, char **a) { g_r = a[1]; g_a = a[2]; g_b = a[3]; return c > 4 ? update_sys_swap() : !copy_aside(); }  /* 4: the whole last step; the installer's page never comes here */
''' % (ROOT, )
def put(p, s=None): os.makedirs(os.path.dirname(p), exist_ok=True); open(p, 'w').write(s if s is not None else os.path.basename(p))
def files(p): return sorted(os.path.relpath(os.path.join(d, f), p) for d, _, fs in os.walk(p) for f in fs)
bad = n = 0
def check(what, ok, more=''):
    global bad, n; n += 1; bad += not ok; print(('PASS ' if ok else 'FAIL ') + what, '' if ok else more)
try:
    put(T + '/inc/ffd_testhooks.h', '#define FFD_TEST_HOOKS 1\n'); put(T + '/t.c', MAIN)
    subprocess.run(['cc', '-D__ANDROID__', '-g', '-w', '-fsanitize=address,undefined', '-I' + T + '/inc', '-I' + SDL, '-I' + JNI, *(['-I' + JNI + '/' + d for d in ('darwin', 'linux') if os.path.isdir(JNI + '/' + d)]),
                    '-I' + ROOT + '/src/host', '-I' + ROOT + '/src/runtime', '-o', T + '/t', T + '/t.c'], check=True)
    def run(r, a='saves', b='saves'): return subprocess.run([T + '/t', r, a, b], capture_output=True).returncode == 0
    r = T + '/r'; c = r + '/before-update'
    for f in ('save.bin', 'save.bin.bak', 'place.bin', 'mapseen.bin', 'ffl.bin'): put(f'{r}/saves/files/{f}')
    put(r + '/settings.ini'); put(r + '/config.txt'); put(r + '/runs/notes.txt'); put(r + '/v113/files/save.bin', 'old')
    for x in 'abc': put(f'{r}/runs/{x}/run.txt', x); put(f'{r}/runs/{x}/saves/files/save.bin', x); put(f'{r}/runs/{x}/saves/files/place.bin', x)
    open(r + '/saves/files/big.bin', 'wb').truncate(5 << 20)
    want = sorted(['settings.ini', 'config.txt', 'saves-1.1.3/save.bin'] + ['saves/' + f for f in ('save.bin', 'save.bin.bak', 'place.bin', 'mapseen.bin', 'ffl.bin')] + [f'runs/{x}/{f}' for x in 'abc' for f in ('run.txt', 'saves/save.bin', 'saves/place.bin')])
    ok = run(r, b='v113'); check('the whole folder, every run, a file among the runs, a large stray file', ok and files(c) == want, files(c))
    os.remove(r + '/saves/files/place.bin'); shutil.rmtree(r + '/runs/a'); put(r + '/saves/files/save.bin', '2'); ok = run(r)
    check('one copy, the newest', ok and open(c + '/saves/save.bin').read() == '2' and not os.path.exists(c + '/saves/place.bin') and not os.path.exists(c + '/runs/a') and [f for f in os.listdir(r) if f.startswith('before')] == ['before-update'], os.listdir(r))
    put(c + '.new/x/y'); put(c + '.old/z'); check('leftovers of a cut-off try', run(r) and not os.path.exists(c + '.new') and not os.path.exists(c + '.old'))
    os.rename(c, c + '.old'); check('cut off between the two renames', run(r) and os.path.isdir(c) and not os.path.exists(c + '.old'))
    put(T + '/keep/k')
    for x in ('', '.new', '.old'): shutil.rmtree(c + x, ignore_errors=True); os.symlink(T + '/keep', c + x)
    check('links in the way go, never what they point to', run(r) and os.path.exists(T + '/keep/k') and not os.path.islink(c))
    t = {f: open(c + '/' + f, 'rb').read() for f in files(c)}; o = subprocess.run([T + '/t', r, 'saves', 'saves'], capture_output=True, text=True, env={**os.environ, 'ROOM': '20000'})
    need = [int(l[6:]) for l in o.stdout.split('\n') if l.startswith('needs ')]; whole = 20000 + (need or [0])[0]
    check('no room: says how much is missing, the last copy stays, nothing is begun', o.returncode and len(need) == 1 and need[0] > 0 and {f: open(c + '/' + f, 'rb').read() for f in files(c)} == t and not os.path.exists(c + '.new'), o.stdout)
    check('with exactly that much it goes', subprocess.run([T + '/t', r, 'saves', 'saves'], capture_output=True, env={**os.environ, 'ROOM': str(whole)}).returncode == 0)
    if os.getuid():
        os.chmod(r + '/saves/files/save.bin', 0); check('no copy of the save = no update, the last copy stays', not run(r) and open(c + '/saves/save.bin').read() == '2'); os.chmod(r + '/saves/files/save.bin', 0o644)
    # what can't be read is not "there is none": no copy, so no installation, and the last copy stays byte for byte. In the counting (1) and in the copy (2)
    put(r + '/v113/files/save.bin', 'old'); put(r + '/saves/files/save.bin', '3'); run(r, b='v113'); put(r + '/saves/files/save.bin', '4')
    def everything(): return {f: open(f'{r}/{f}', 'rb').read() for f in files(r) if not f.startswith('before-update.')}
    def fails(what, spec, a='saves', b='v113', left=()):
        was = everything(); o = subprocess.run([T + '/t', r, a, b], capture_output=True, text=True, env={**os.environ, 'FAIL': spec})
        more = [f for f in os.listdir(r) if f.startswith('before-update')]
        check(what, o.returncode == 1 and 'made to fail' in o.stdout and everything() == was and sorted(more) == sorted(['before-update', *left]), f"code {o.returncode}, {more}, last copy {'kept' if everything() == was else 'CHANGED'}: {o.stdout[-160:]!r}")
    IO, NO, ACC = errno.EIO, errno.ENOENT, errno.EACCES
    for at, nth in (('counting', 1), ('copying', 2)):
        for w in ('saves/files', 'runs', 'runs/b/saves/files', 'v113/files'):
            fails(f'{at}: {w} doesn\'t open', f'opendir {w} {ACC} {nth}'); fails(f'{at}: {w} breaks off while it is read', f'readdir {w} {IO} {nth}')
        for w in ('saves/files/save.bin', 'runs/b', 'runs/b/saves/files/save.bin', 'v113/files/save.bin'): fails(f'{at}: nothing can be learned about {w}', f'stat {w} {IO} {nth}')
    fails('a folder of the copy can\'t be made', f'mkdir before-update.new/runs/b {ACC} 1')
    def fine(what, spec): check(what, subprocess.run([T + '/t', r, 'saves', 'v113'], capture_output=True, env={**os.environ, 'FAIL': spec}).returncode == 0)
    fine('no runs folder at all is fine', f'opendir runs {NO} 0'); fine('a run without a save is fine', f'opendir runs/b/saves/files {NO} 0')
    check('and nothing in the way: the newest is copied', run(r, b='v113') and open(c + '/saves/save.bin').read() == '4')
    t = {f: open(f'{c}/{f}', 'rb').read() for f in files(c)}; os.rename(c, c + '.old'); o = subprocess.run([T + '/t', r, 'saves', 'v113'], capture_output=True, env={**os.environ, 'FAIL': f'rename before-update.old {IO} 1'})
    check('cut off between the two renames, and the last copy can\'t be moved back: it stays where it is', o.returncode == 1 and os.path.isdir(c + '.old') and {f: open(f'{c}.old/{f}', 'rb').read() for f in files(c + '.old')} == t)
    check('the next try has it again', run(r, b='v113') and not os.path.exists(c + '.old') and {f: open(f'{c}/{f}', 'rb').read() for f in files(c)} == t)
    # the note says "install" before the installer comes: without it nobody could tell the player that nothing was installed
    WHY = re.findall(r'UPDATE_\w+', re.sub(r'/\*.*?\*/', '', re.search(r'UPDATE_FINE,.*?\} update_why_t', open(ROOT + '/src/host/update.h').read(), re.S)[0], flags=re.S))
    def swap(spec):
        put(r + '/update/new.apk'); put(r + '/update/note.txt', 'FFDimensions update\nfrom=0.9.6\nto=0.9.7\nstep=ready\n'); o = subprocess.run([T + '/t', r, 'saves', 'v113', 'swap'], capture_output=True, text=True, env={**os.environ, 'FAIL': spec}); return o.returncode - 256, o.stdout, open(r + '/update/note.txt').read()
    k, o, note = swap(f'rename update/note.txt.tmp {errno.ENOSPC} 1'); check('the note can\'t be written: no installer, and the page says why', k == -100 - WHY.index('UPDATE_NO_ROOM') and 'made to fail' in o and 'installer' not in o and 'step=ready' in note, f'{k} {o[-200:]!r}')
    k, o, note = swap('none x 1 1'); check('else the installer comes, and the note says so', k == -1 and "over to Android's installer" in o and 'step=install' in note, f'{k} {o[-200:]!r}'); shutil.rmtree(r + '/update')
    k, o, note = swap(f'opendir runs {ACC} 2'); check('no whole copy: no installer, and the page says so', k == -100 - WHY.index('UPDATE_SAVES') and 'installer' not in o and 'step=ready' in note, f'{k} {o[-200:]!r}')
    os.makedirs(T + '/e'); check('never saved yet', run(T + '/e'))
finally: shutil.rmtree(T)
print(f'{n - bad} of {n} right'); sys.exit(bad != 0)
