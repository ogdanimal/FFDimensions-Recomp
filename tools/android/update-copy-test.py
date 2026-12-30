#!/usr/bin/env python3
"""The copy of the player's things before an update on Android (src/host/update_android.c), on this computer with made-up folders.
   update-copy-test.py JNI_INCLUDE SDL_INCLUDE     (a JDK's include folder with jni.h; SDL's include folder)"""
import os, shutil, subprocess, sys, tempfile
JNI, SDL = sys.argv[1:3]
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '../..'))
T = tempfile.mkdtemp()
MAIN = '''#include <stdarg.h>
#include "%s/src/host/update_android.c"
static const char *g_r, *g_a, *g_b;
const char *datadir_root(void) { return g_r; }
const char *datadir_settings_path(void) { static char p[1300]; snprintf(p, sizeof p, "%%s/settings.ini", g_r); return p; }
void datadir_paths(ffd_ver_t v, ffd_paths_t *p) { snprintf(p->saves, sizeof p->saves, "%%s/%%s", g_r, v == FFD_V120 ? g_a : g_b); }
void rt_log(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); }
const char *update_ver_own(void) { return "0.9.6"; }
int update_ver_ok(const char *v) { return v != 0; }
int update_ver_newer(const char *a, const char *b) { return a != b; }
long long datadir_free_bytes(const char *p) { (void)p; return getenv("ROOM") ? atoll(getenv("ROOM")) : -1; }
void update_need(int64_t n) { printf("needs %%lld\\n", (long long)n); }
void *SDL_GetAndroidJNIEnv(void) { return 0; }
void *SDL_GetAndroidActivity(void) { return 0; }
const char *SDL_GetAndroidInternalStoragePath(void) { return g_r; }
int main(int c, char **a) { (void)c; g_r = a[1]; g_a = a[2]; g_b = a[3]; return !copy_aside(); }
''' % ROOT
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
    os.makedirs(T + '/e'); check('never saved yet', run(T + '/e'))
finally: shutil.rmtree(T)
print(f'{n - bad} of {n} right'); sys.exit(bad != 0)
