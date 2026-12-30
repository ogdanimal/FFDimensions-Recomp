#!/usr/bin/env python3
"""The update on macOS (src/host/update_mac.c), with a stand-in for the game (updmac-fake.c): the way there, the way back, and a stop after EVERY step.
   updmac-test.py [--old FOLDER] WORKFOLDER SDL_INCLUDE [NAME ...]     WORKFOLDER is new. Builds the stand-in itself. No window, no network, nothing outside WORKFOLDER
   --package ZIP VERSION: a real package of ours, before it goes out: that updater unpacks it once and lets it check itself. Nothing is swapped, the game isn't started
   --old FOLDER: a checkout of a release that is out. "0.9.6" then has THAT updater, as a player's game has: it does the update to the new one, and the way back ends in it
After each case: what a player starts is ONE whole version, the hidden folder is gone in the end, and the player's own files are untouched."""
import fcntl, os, plistlib, re, shutil, struct, subprocess, sys, time, zipfile
from concurrent.futures import ThreadPoolExecutor
OLD = os.path.abspath(sys.argv[2]) if sys.argv[1] == '--old' else None
if OLD: del sys.argv[1:3]
PACKAGE = sys.argv[2:4] if sys.argv[1] == '--package' else None
if PACKAGE: del sys.argv[1:4]
WORK, SDL = map(os.path.abspath, sys.argv[1:3]); ONLY = sys.argv[3:]
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '../..'))
WHY = {n: i for i, n in enumerate(re.findall(r'UPDATE_\w+', re.sub(r'/\*.*?\*/', '', re.search(r'UPDATE_FINE,.*?\} update_why_t', open(ROOT + '/src/host/update.h').read(), re.S)[0], flags=re.S)))}
os.makedirs(WORK + '/inc'); open(WORK + '/inc/ffd_testhooks.h', 'w').write('#define FFD_TEST_HOOKS 1\n')
def program(v):
    o = f'{WORK}/ffd-{v}'; root = ROOT; new = []
    if OLD and v == '0.9.6':  # its sources, with today's stand-in around them
        root = WORK + '/old'; shutil.copytree(OLD + '/src', root + '/src'); os.makedirs(root + '/tools/mac'); shutil.copy(ROOT + '/tools/mac/updmac-fake.c', root + '/tools/mac/')
        if not os.path.exists(root + '/src/host/atom.h'): new = ['-include', ROOT + '/src/host/atom.h']  # (its numbers between threads were plain ones; the stand-in names today's types)
    subprocess.run(['clang', '-O1', '-std=gnu11', '-arch', 'arm64', '-mmacosx-version-min=13.0', '-w', f'-DFFD_APP_VERSION="{v}"', '-I' + WORK + '/inc', '-I' + SDL, '-I' + root + '/src/runtime', *new, '-o', o,
                    root + '/tools/mac/updmac-fake.c', '-framework', 'CoreFoundation', '-framework', 'Security'], check=True)
    return o
EXE = {v: program(v) for v in ('0.9.5', '0.9.6', '0.9.7', '0.9.8')}

def app(path, v, behave, ident='com.example.updmac'):  # a whole signed app
    for d in ('MacOS', 'Resources/fonts'): os.makedirs(f'{path}/Contents/{d}')
    shutil.copy(EXE[v], path + '/Contents/MacOS/ffd')
    plistlib.dump({'CFBundleIdentifier': ident, 'CFBundleExecutable': 'ffd', 'CFBundleShortVersionString': v, 'CFBundlePackageType': 'APPL'}, open(path + '/Contents/Info.plist', 'wb'))
    open(path + '/Contents/Resources/behave.txt', 'w').write(behave)
    open(path + '/Contents/Resources/fonts/NotoSans-Regular.ttf', 'wb').write((v * 5000).encode() + os.urandom(3000))
    subprocess.run(['codesign', '--force', '-s', '-', path], check=True, capture_output=True)
def files(top):
    return {os.path.relpath(os.path.join(d, x), top): (open(os.path.join(d, x), 'rb').read(), os.stat(os.path.join(d, x)).st_mode & 0o111 != 0) for d, _, fs in os.walk(top) for x in fs}
def zipped(path, tree, top='FFDimensions-macos-arm64-v0.9.7', after=None):
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED) as z:
        for n in ('', 'FFDimensions.app/', 'FFDimensions.app/Contents/'):
            i = zipfile.ZipInfo(f'{top}/{n}', (2026, 12, 29, 12, 0, 0)); i.external_attr = 0o40755 << 16; i.create_system = 3; z.writestr(i, b'')
        for n, (b, x) in tree.items():
            i = zipfile.ZipInfo(f'{top}/{n}', (2026, 12, 29, 12, 0, 0)); i.external_attr = (0o100755 if x else 0o100644) << 16; i.create_system = 3; z.writestr(i, b, zipfile.ZIP_DEFLATED)
    if after:
        b = bytearray(open(path, 'rb').read()); r = after(b); open(path, 'wb').write(b if r is None else r)

class Case:
    def __init__(s, name, behave='lives', own='lives', leaf='FFDimensions.app', after=None, change=None, ident='com.example.updmac', top='FFDimensions-macos-arm64-v0.9.7'):
        k = re.sub(r'[^A-Za-z0-9]+', '-', name)
        s.more = {}; s.name, s.bad, s.dir, s.log, s.zip = name, [], f'{WORK}/{k}/in', f'{WORK}/{k}/log', f'{WORK}/{k}/new.zip'
        s.app, s.side = f'{s.dir}/{leaf}', f'{s.dir}/.{leaf}.update'
        os.makedirs(s.dir); app(s.app, '0.9.6', own); s.old = files(s.app)
        app(f'{WORK}/{k}/new/FFDimensions.app', '0.9.7', behave, ident); s.new = files(f'{WORK}/{k}/new/FFDimensions.app')
        z = {'FFDimensions.app/' + n: b for n, b in s.new.items()}; z.update({n: (n.encode(), False) for n in ('README.txt', 'THIRD-PARTY.txt', 'recomplauncher.json')})
        if change: change(z)
        zipped(s.zip, z, top, after)
        open(s.dir + '/mine.sav', 'wb').write(b'mine')
    def run(s, update=False, wait=True, exe=None, **env):
        e = {**os.environ, 'FAKE_LOG': s.log, 'FFD_NO_DIALOGS': '1', 'FFD_TEST_UPDATE_DIRECT': '1', **{k: str(v) for k, v in env.items()}}
        if update: e['FAKE_ZIP'] = s.zip
        p = subprocess.Popen([exe or s.app + '/Contents/MacOS/ffd'], env=e, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        return s.wait(p) if wait else p
    def wait(s, p):  # until this program, its guard and what that one opened are all gone: they share the pipe
        try: t = p.communicate(timeout=60)[1]
        except subprocess.TimeoutExpired: subprocess.run(['pkill', '-9', '-f', re.escape(os.path.dirname(s.dir)) + '/']); raise  # (only what runs from this case's own folder)
        open(s.log + '.err', 'ab').write(t); return p.returncode
    def said(s): return open(s.log).read().split('\n')[:-1] if os.path.exists(s.log) else []
    def err(s): return open(s.log + '.err', errors='replace').read()
    def check(s, ok, what):
        if not ok: s.bad.append(what)
    def whole(s, when):  # the app a player starts is one whole version. Returns it
        f = files(s.app); v = [v for v, t in (('0.9.6', s.old), ('0.9.7', s.new), *s.more.items()) if t == f]
        s.check(len(v) == 1, f'{when}: no whole app'); s.check(open(s.dir + '/mine.sav', 'rb').read() == b'mine', f'{when}: my file')
        return v[0] if v else None
    def end(s, version, runs=2, also=()):  # some ordinary starts later: one version, nothing left over
        for _ in range(runs): s.run()
        v = s.whole('end'); s.check(v == version, f'end: {v} instead of {version}')
        got = set(os.listdir(s.dir)); want = {'mine.sav', os.path.basename(s.app), *also}; s.check(got == want, f'end: {sorted(got)} instead of {sorted(want)}')
        s.check(subprocess.run(['codesign', '--verify', '--strict', s.app], capture_output=True).returncode == 0, 'end: the signature is broken')
        s.check(s.said()[-1:] in ([f'{version} lived'], [f'{version} runs']), f'end: last words {s.said()[-3:]}')

cases = {}
def case(f): cases[f.__name__.replace('_', ' ')] = f; return f
@case
def good(n): c = Case(n); r = c.run(True); c.check(r == 0 and c.whole('after') == '0.9.7', f'code {r}'); c.check(c.said() == ['0.9.6 runs', '0.9.7 runs', '0.9.7 lived'], str(c.said())); c.check(not os.path.exists(c.side), 'cleared at once'); c.end('0.9.7'); return c
@case
def another_name(n): c = Case(n, leaf='My Dimensions Ü.app'); c.run(True); c.check(c.whole('after') == '0.9.7', 'after'); c.end('0.9.7'); return c
@case
def its_own_first_run_after_open(n):  # as `good`, but with macOS' own `open` for the way back
    c = Case(n, behave='crash'); c.run(True, FAKE_NOTRY=1, FFD_TEST_UPDATE_STOP=11); c.check(c.whole('after') == '0.9.6', 'after'); c.run(); c.check('0.9.6 runs, went back' in c.said(), str(c.said())); c.end('0.9.6'); return c
AFTER = {1: '0.9.6', 2: '0.9.6', 3: '0.9.6', 4: '0.9.6', 5: '0.9.7', 6: '0.9.6', 7: '0.9.7', 8: '0.9.7', 10: '0.9.7', 11: '0.9.6', 12: '0.9.6', 14: '0.9.7'}
END = {**AFTER, 10: '0.9.6'}
for _i in AFTER:
    def stop(n, i=_i):
        c = Case(n, behave='crash' if i in (10, 11, 12) else 'lives'); c.run(True, FFD_TEST_UPDATE_STOP=i)
        v = c.whole('after the stop'); c.check(v == AFTER[i], f'after the stop: {v}'); c.check('TEST: stopped' in c.err(), 'the stop never came')
        if i == 7: c.run(FFD_TEST_UPDATE_STOP=13); c.check('after step 13' in c.err(), 'no stop 13'); c.whole('second stop')
        c.run(); c.whole('one start later'); c.end(END[i])
        c.check(sum('went back' in l for l in c.said()) == {6: 1, 10: 1, 11: 1}.get(i, 0), f'words of going back: {c.said()}'); return c
    cases[f'stop after step {_i}'] = stop
@case
def half_cleared_away(n):  # stopped while the old app was being deleted: half of it is no "app somebody has changed"
    c = Case(n); c.run(True, FFD_TEST_UPDATE_STOP=14); shutil.rmtree(c.side + '/going/Contents/_CodeSignature'); os.remove(c.side + '/going/Contents/Info.plist'); c.run(); c.end('0.9.7'); return c
@case
def old_one_put_back_by_hand_with_a_file(n):  # the note is still there; the app in the hidden folder has something of the player's in it: it stays
    c = Case(n, behave='crash'); c.run(True, FFD_TEST_UPDATE_STOP=11); open(f'{c.side}/{os.path.basename(c.app)}/Contents/Resources/mine.txt', 'w').write('mine'); c.run(); c.end('0.9.6', also=('FFDimensions 0.9.7.app',)); return c
def goes_back(n, **k):
    env = k.pop('env', {}); c = Case(n, **k); c.run(True, FAKE_NOTRY=1, **env); v = c.whole('after'); c.check(v == '0.9.6', f'after: {v}')
    c.check(sum('went back' in l for l in c.said()) == 1, f'words of going back: {c.said()}'); c.end('0.9.6'); return c
cases['new one crashes'] = lambda n: goes_back(n, behave='crash')
cases['new one ends with 3'] = lambda n: goes_back(n, behave='exit3')
cases['new one ends without a word'] = lambda n: goes_back(n, behave='wait')
@case
def the_one_step_refused(n):  # nothing has changed: the old one opens again, the core says why (stays 0 = no better reason)
    c = Case(n); c.run(True, FFD_TEST_UPDATE_REFUSE=1); c.check(c.said() == ['0.9.6 runs', '0.9.6 stays 0', '0.9.6 runs', '0.9.6 lived'], str(c.said())); c.end('0.9.6'); return c
@case
def no_guard_no_update(n):  # nobody would put the old one back if the new one ended before its first line (here it does)
    c = Case(n, behave='crash'); c.run(True, FAKE_NOTRY=1, FFD_TEST_UPDATE_NOGUARD=1); c.check(c.whole('after') == '0.9.6', 'after'); c.check(c.said() == ['0.9.6 runs', '0.9.6 stays 0', '0.9.6 runs', '0.9.6 lived'], str(c.said())); c.end('0.9.6'); return c
@case
def its_file_never_fits(n):  # a drive that gives the program's file another number each time: one new start, then the game plays, and says no to an update
    c = Case(n)
    try: c.run(FFD_TEST_UPDATE_FOREIGN=1)
    except subprocess.TimeoutExpired: c.check(False, 'it never opens'); return c
    c.check(c.err().count('that one opens') == 1 and 'without updates' in c.err() and c.said() == ['0.9.6 runs', '0.9.6 lived'], f"{c.err().count('that one opens')} new starts, {c.said()}")
    c.run(True, FFD_TEST_UPDATE_FOREIGN=1); c.check(c.said()[2:] == ['0.9.6 runs', f"0.9.6 can {WHY['UPDATE_SECOND_GAME']}"], str(c.said())); c.end('0.9.6'); return c
@case
def round_and_round_ends_by_the_count(n):  # the reason of the endless swapping is put back in (BLIND): the count in the note alone must end it
    c = Case(n, behave='crash'); c.run(True, FAKE_NOTRY=1, FFD_TEST_UPDATE_STOP=11); whole_app(c, '0.9.7'); t = time.time(); c.run(FFD_TEST_UPDATE_BLIND=1, FAKE_HOW='lives'); c.check(time.time() - t < 20, 'too long')
    c.check('swapped 3 times already' in c.err() and c.err().count('back to') == 2, f"swaps: {c.err().count('back to')}"); c.check("can't be put back" in c.err(), 'the player gets no word'); c.check(c.said()[-1] == '0.9.7 lived', f'nothing starts: {c.said()}'); return c
@case
def no_note_no_swap(n):  # the disk is full or locked: the count can't be written, so nothing is swapped, what is there starts
    c = Case(n, behave='wait'); c.run(True, FFD_TEST_UPDATE_STOP=5); t = open(c.side + '/note.txt').read().replace('starts=1', 'starts=2'); open(c.side + '/note.txt', 'w').write(t); os.chmod(c.side, 0o500); c.run(FAKE_HOW='lives'); os.chmod(c.side, 0o700)
    c.check(c.whole('after') == '0.9.7' and c.said()[-2:] == ['0.9.7 runs, no way back', '0.9.7 lived'] and "note can't be written" in c.err(), f'{c.said()}'); return c
@case
def closed_properly(n):
    c = Case(n, behave='closing'); c.run(True)
    for i in range(3): c.check(c.whole(f'close {i}') == '0.9.7', f'close {i}: went back'); c.run()
    c.check(not any('went back' in l for l in c.said()), 'went back'); return c
@case
def killed_twice_with_its_guard(n):  # a power cut in the first start, and in the second
    c = Case(n, behave='wait')
    for i in range(2):
        p = c.run(not i, wait=False); t = time.time()
        while c.said().count('0.9.7 runs') <= i and time.time() < t + 20: time.sleep(.02)
        g = subprocess.run(['pgrep', '-f', re.escape(c.side) + '/.*--update-guard'], capture_output=True, text=True).stdout.split(); c.check(len(g) == 1, f'guards: {g}')
        for q in g: os.kill(int(q), 9)
        p.kill(); c.wait(p); c.check(c.whole(f'cut {i}') == '0.9.7', f'cut {i}')
    c.run(); c.check(c.whole('third') == '0.9.6', 'twice in a row: back'); c.check(c.said().count('0.9.7 runs') == 2, f'started once more: {c.said()}'); c.check('0.9.6 runs, went back' in c.said(), 'no word'); c.end('0.9.6'); return c
@case
def the_note_cannot_say_that_it_lives(n):  # a full disk just then: the old version stays whole beside it, and a later start clears up. That one is cut off after its first deletion, too
    c = Case(n); c.run(True, FAKE_NO_NOTE='0.9.7'); old = f'{c.side}/{os.path.basename(c.app)}'; note = lambda: open(c.side + '/note.txt').read() if os.path.exists(c.side + '/note.txt') else 'no note'
    c.check(c.whole('after') == '0.9.7' and c.said()[-1] == '0.9.7 lived', f'after: {c.said()}'); c.check(os.path.isdir(old) and files(old) == c.old, 'the old version is not whole any more'); c.check('step=swap' in note(), note())
    c.check("the old version stays" in c.err(), 'nothing said about it')
    c.run(FAKE_NO_NOTE='0.9.7'); c.check(os.path.isdir(old) and files(old) == c.old and c.whole('again') == '0.9.7', 'the second time')
    c.run(FFD_TEST_UPDATE_STOP=15); c.check('after step 15' in c.err(), 'the stop never came'); c.check('step=lives' in note(), note()); c.check(os.path.isdir(c.side + '/going') and files(c.side + '/going') != c.old, 'nothing was deleted yet')
    c.whole('cut off'); c.run(); c.check(not os.path.exists(c.side), 'cleared later'); c.end('0.9.7'); c.check(not any('went back' in l for l in c.said()), 'went back'); return c
@case
def the_note_works_the_second_time(n):  # the same run tries again, and only then the old one goes
    c = Case(n); t = time.time(); c.run(True, FAKE_NO_NOTE='0.9.7:1'); c.check(time.time() - t > 1, 'too early'); e = c.err(); c.check('the old version stays' in e and '0.9.7 lives\n' in e.split('the old version stays')[1], e[-300:])
    c.check(not os.path.exists(c.side) and c.said()[-1] == '0.9.7 lived', f'cleared in the same run: {c.said()}'); c.end('0.9.7'); return c
def on_to_the_next(n, behave, end):  # what came in by an update does the next one: 0.9.6 -> 0.9.7 -> 0.9.8
    c = Case(n); c.run(True); c.check(c.whole('first') == '0.9.7', 'first'); p = f'{os.path.dirname(c.dir)}/next/FFDimensions.app'; app(p, '0.9.8', behave); c.more['0.9.8'] = files(p); z = f'{os.path.dirname(c.dir)}/next.zip'
    zipped(z, {'FFDimensions.app/' + k: b for k, b in files(p).items()}, 'FFDimensions-macos-arm64-v0.9.8'); c.run(FAKE_ZIP=z, FAKE_FROM='0.9.7', FAKE_TO='0.9.8', FAKE_NOTRY=1); v = c.whole('second'); c.check(v == end, f'second: {v}, {c.said()}')
    c.check(any('went back' in l for l in c.said()) == (end == '0.9.7'), str(c.said())); c.end(end); return c
cases['on to the next version'] = lambda n: on_to_the_next(n, 'lives', '0.9.8')
cases['on to the next version, which crashes'] = lambda n: on_to_the_next(n, 'crash', '0.9.7')
def hangs(n, sig):  # it never says a word and never ends. Nobody may end it but the player: until then nothing changes, and then the old one is back
    c = Case(n, behave='hang'); p = c.run(True, wait=False); t = time.time()
    while '0.9.7 runs' not in c.said() and time.time() < t + 20: time.sleep(.02)
    guard = lambda: subprocess.run(['pgrep', '-f', re.escape(c.side) + '/.*--update-guard'], capture_output=True, text=True).stdout.split()
    time.sleep(6); c.check(p.poll() is None and len(guard()) == 1 and c.whole('while it hangs') == '0.9.7' and c.said() == ['0.9.6 runs', '0.9.7 runs'], f'while it hangs: guards {guard()}, {c.said()}')
    t = time.time(); p.send_signal(sig); c.wait(p); c.check(time.time() - t < 10, f'{time.time() - t:.0f} s'); v = c.whole('after'); c.check(v == '0.9.6' and c.said()[2:] == ['0.9.6 runs, went back', '0.9.6 lived'], f'after: {v}, {c.said()}')
    c.check(not guard(), 'a guard is left'); c.end('0.9.6'); return c
cases['new one hangs, force quit'] = lambda n: hangs(n, 9)
cases['new one hangs, asked to end'] = lambda n: hangs(n, 15)
def refused(n, want, env={}, before=None, **k):
    c = Case(n, **k)
    if before: before(c)
    r = c.run(True, **env); c.check(any(l == '0.9.6 ' + want or (want == 'try' and l.startswith('0.9.6 try')) for l in c.said()), f'wanted "{want}", said {c.said()}, code {r}')
    c.check(c.whole('after') == '0.9.6', 'after'); c.check(sorted(os.listdir(c.dir)) == sorted(['mine.sav', os.path.basename(c.app)]), f'left: {os.listdir(c.dir)}'); return c
def simple(name, want, **k): cases[name] = lambda n: (lambda c: (c.end('0.9.6'), c)[1])(refused(n, want, **k))
def flip(b, sig, off, val, size='<H'): struct.pack_into(size, b, b.rindex(sig) + off, val)
C = b'PK\1\2'; A = 'FFDimensions.app/Contents/'; X = (b'x', False)
def junk(name, **k): simple('zip, ' + name, f"unpack {WHY['UPDATE_WRONG_FILE']}", **k)
junk('..', change=lambda z: z.update({A + '../../../out.txt': X}))
junk('full path', change=lambda z: z.update({A + '/c.txt': X}))
junk('hidden file', change=lambda z: z.update({A + 'Resources/.x': X}))
junk('same name in other letters', change=lambda z: z.update({A + 'resources/BEHAVE.txt': X}))
junk('another folder', change=lambda z: z.update({'saves/mine.sav': X}))
junk('beside Contents', change=lambda z: z.update({'FFDimensions.app/x.txt': X}))
junk('no program', change=lambda z: z.pop(A + 'MacOS/ffd'))
junk('a program that may not run', change=lambda z: z.update({A + 'MacOS/ffd': (z[A + 'MacOS/ffd'][0], False)}))
junk('no app', change=lambda z: [z.pop(k) for k in list(z) if k.startswith('FFD')])
junk('too many files', change=lambda z: z.update({f'{A}Resources/f{i}.txt': X for i in range(220)}))
junk('a file added to the signed ones', change=lambda z: z.update({A + 'Resources/more.txt': X}))
junk('a file missing', change=lambda z: z.pop(A + 'Resources/behave.txt'))
junk('a file changed', change=lambda z: z.update({A + 'Resources/behave.txt': X}))
junk('another app', ident='com.example.other')
junk('a link', after=lambda b: flip(b, C, 40, 0xA1FF))
junk('locked with a password', after=lambda b: flip(b, C, 8, 1))
junk('another way of packing', after=lambda b: flip(b, C, 10, 12))
junk('data outside', after=lambda b: flip(b, C, 42, 0x7ffffff0, '<I'))
junk('cut off', after=lambda b: b[:-200])
junk('something behind it', after=lambda b: b + b'x')
junk('one bit in the data', after=lambda b: b.__setitem__(len(b) // 2, b[len(b) // 2] ^ 4))
junk('empty', after=lambda b: b'')
junk('two folders on top', after=lambda b: b.replace(b'FFDimensions-macos-arm64-v0.9.7/README', b'FFDimensions-macos-arm64-v0.9.8/README'))
def sizes(b, off, val):  # of the app's own files, not of a text beside it
    i = b.index(b'Contents/Resources/behave.txt', b.index(C)); i = b.rindex(C, 0, i); struct.pack_into('<I', b, i + off, val)
junk('wrong checksum', after=lambda b: sizes(b, 16, 1234567))
junk('size too small', after=lambda b: sizes(b, 24, 1))
junk('size too large', after=lambda b: sizes(b, 24, 0x7fffffff))
simple('cancelled', f"unpack {WHY['UPDATE_BROKEN_OFF']}", env={'FAKE_CANCEL': 1})
simple('own check says no', f"try {WHY['UPDATE_NOT_PASSED']}", behave='badcheck')
simple('disk that cannot swap', f"can {WHY['UPDATE_DRIVE']}", env={'FFD_TEST_UPDATE_NOSWAP': 1})
simple('no room', f"can {WHY['UPDATE_NO_ROOM']}", env={'FAKE_ROOM': 50000000})
@case
def no_free_name(n):  # nine folders of somebody else's
    c = Case(n); s = [c.side + x for x in ('', *'23456789')]; [(os.makedirs(x), open(x + '/x', 'w').close()) for x in s]; c.run(True); c.check(c.said()[-2:] == ['0.9.6 left .FFDimensions.app.update to .FFDimensions.app.update9', f"0.9.6 can {WHY['UPDATE_LEFTOVERS']}"], str(c.said())); c.end('0.9.6', also=[os.path.basename(x) for x in s]); return c
@case
def no_right_to_write(n):
    c = Case(n); os.chmod(c.dir, 0o555)
    try: c.run(True)
    finally: os.chmod(c.dir, 0o755)
    c.check(f"0.9.6 can {WHY['UPDATE_NO_RIGHTS']}" in c.said(), str(c.said())); c.end('0.9.6'); return c
@case
def second_game(n):
    c = Case(n); p = c.run(wait=False, FAKE_STAY=4000); time.sleep(1); c.run(True); c.check(f"0.9.6 can {WHY['UPDATE_SECOND_GAME']}" in c.said(), str(c.said())); c.wait(p); c.whole('after')
    c.run(True); c.check(c.whole('alone') == '0.9.7', 'alone'); c.end('0.9.7'); return c
@case
def three_updates_at_once(n):
    c = Case(n); a = [c.run(True, wait=False) for _ in range(3)]; [c.wait(p) for p in a]; v = c.whole('after'); c.end(v); return c
def from_below(n, want, **env):  # a game started while another one held the file has no lock on it; that one updates, and the older game, still running, updates as well
    c = Case(n); f = open(c.app + '/Contents/MacOS/ffd', 'rb'); fcntl.flock(f, fcntl.LOCK_EX); p = c.run(True, wait=False, FAKE_LATE=10000, **env); time.sleep(6); f.close()
    c.run(True); c.check(c.whole('updated') == '0.9.7', 'updated'); c.wait(p)
    c.check(f"0.9.6 {want} {WHY['UPDATE_SECOND_GAME']}" in c.said(), str(c.said())); c.check(c.whole('after') == '0.9.7' and c.said().count('0.9.7 lived') == 1, f'after: {c.said()}'); c.end('0.9.7'); return c
cases['older game asks'] = lambda n: from_below(n, 'can')
cases['older game updates'] = lambda n: from_below(n, 'unpack', FAKE_NOCAN=1)
@case
def started_during_the_step(n):  # the program was the old one, the app is the new one a moment later: the new one opens
    c = Case(n); f = open(c.app + '/Contents/MacOS/ffd', 'rb'); fcntl.flock(f, fcntl.LOCK_EX); p = c.run(wait=False); time.sleep(1); k = os.path.dirname(c.dir)
    os.rename(c.app, k + '/old.app'); shutil.copytree(k + '/new/FFDimensions.app', c.app); f.close(); c.wait(p); c.check(c.said() == ['0.9.7 runs', '0.9.7 lived'], str(c.said())); c.end('0.9.7'); return c
@case
def started_twice_the_other_plays(n):  # the watched start ends without a word while the player's second one still loads: no way back under its feet
    c = Case(n, behave='wait'); p = c.run(True, wait=False); t = time.time()
    while '0.9.7 runs' not in c.said() and time.time() - t < 15: time.sleep(.05)
    q = c.run(wait=False, FAKE_HOW='lives', FAKE_LATE=7000); c.wait(p); c.check(c.whole('after') == '0.9.7', 'after'); c.wait(q)
    c.check('0.9.7 lived' in c.said() and not any('went back' in l for l in c.said()), str(c.said()))
    for _ in range(2): c.run(FAKE_HOW='lives')
    c.end('0.9.7', runs=0); return c
@case
def second_start_ends_at_once(n):  # it finds the data folder in use and closes properly: that says nothing about the watched one
    c = Case(n, behave='wait'); p = c.run(True, wait=False); t = time.time()
    while '0.9.7 runs' not in c.said() and time.time() - t < 15: time.sleep(.05)
    c.run(FAKE_HOW='closing'); t = open(c.side + '/note.txt').read(); c.check('step=swap\nstarts=1\n' in t, 'its count: ' + repr(t)); c.wait(p); c.check(c.whole('after') == '0.9.6', 'after'); c.end('0.9.6'); return c
@case
def old_app_changed_by_the_player(n):  # their file isn't thrown away with it
    c = Case(n); open(c.app + '/Contents/Resources/my notes.txt', 'w').write('mine'); c.run(True); c.check(c.whole('after') == '0.9.7', 'after')
    kept = 'FFDimensions 0.9.6.app'; c.check(os.path.exists(f'{c.dir}/{kept}/Contents/Resources/my notes.txt'), f'not kept: {os.listdir(c.dir)}'); c.end('0.9.7', also=(kept,)); return c
@case
def link_in_the_old_app(n):  # it leads elsewhere: nothing there is taken away
    c = Case(n); away = os.path.dirname(c.dir) + '/away'; os.makedirs(away); open(away + '/precious', 'w').write('x'); os.symlink(away, c.app + '/Contents/Resources/deps')
    subprocess.run(['codesign', '--force', '-s', '-', c.app], capture_output=True); c.run(True); c.run(); c.check(c.whole('after') == '0.9.7', 'after'); c.check(os.path.exists(away + '/precious'), 'the file behind the link is gone'); return c
@case
def players_file_in_the_hidden_folder(n):
    c = Case(n); os.makedirs(c.side); open(c.side + '/mine.txt', 'w').write('mine'); c.run(True); c.check(c.whole('after') == '0.9.7', 'after')
    c.check(open(c.side + '/mine.txt').read() == 'mine', 'gone'); c.end('0.9.7', also=(os.path.basename(c.side),)); return c
@case
def hidden_app_opened(n):  # by hand, or by the system: the real one comes
    c = Case(n); c.run(True, FFD_TEST_UPDATE_STOP=4); c.run(exe=f'{c.side}/{os.path.basename(c.app)}/Contents/MacOS/ffd'); c.check(c.said()[-1] == '0.9.6 lived', str(c.said())); c.end('0.9.6'); return c
@case
def another_version_by_hand(n):  # stopped in the middle, then the player lays 0.9.7 there
    c = Case(n); c.run(True, FFD_TEST_UPDATE_STOP=4); shutil.rmtree(c.app); shutil.copytree(os.path.dirname(c.dir) + '/new/FFDimensions.app', c.app); c.run(); c.end('0.9.7'); return c

# ---- a launcher's folder: the player starts the game in it directly, it updates itself, and later the launcher puts a release of its own over it ----
FROM = {'older': '0.9.5', 'same as before': '0.9.6', 'same': '0.9.7', 'newer': '0.9.8'}
def release(c, v, extra=()):  # what the launcher downloaded. `extra`: files only this version has
    p = f'{os.path.dirname(c.dir)}/release-{v}/FFDimensions.app'
    if not os.path.exists(p):
        app(p, v, 'lives')
        for x in extra: os.makedirs(os.path.dirname(f'{p}/{x}'), exist_ok=True); open(f'{p}/{x}', 'w').write(v)
        if extra: subprocess.run(['codesign', '--force', '-s', '-', p], check=True, capture_output=True)
    return p
def whole_app(c, v, **k):  # RecompLauncher (swap.rs): the .app is one unit. The old one goes aside, the new one comes in by a rename
    p = release(c, v, **k); shutil.copytree(p, c.dir + '/.staged.app', symlinks=True); os.rename(c.app, c.dir + '/.aside.app'); os.rename(c.dir + '/.staged.app', c.app); shutil.rmtree(c.dir + '/.aside.app'); c.more[v] = files(p)
def merged(c, v, **k):  # Quiver (install.rs, merge): file by file over what is there, each by a rename, also inside the .app; nothing ever goes
    p = release(c, v, **k)
    for n in files(p):
        to = f'{c.app}/{n}'; os.makedirs(os.path.dirname(to), exist_ok=True); shutil.copy(f'{p}/{n}', to + '.part'); os.rename(to + '.part', to)
    open(c.dir + '/.quiver-version', 'w').write(v); c.more[v] = files(c.app)
OWN = {whole_app: (), merged: ('.quiver-version',)}
def over(n, how, v, first, half=False):
    c = Case(n, behave='closing' if first == 'not lived' else 'lives')
    if first == 'finished': c.run(True); c.check(c.whole('updated') == '0.9.7', 'no update')
    elif first == 'not lived': c.run(True); c.check(os.path.exists(c.side + '/note.txt'), 'nothing is open')
    else: c.run(True, FFD_TEST_UPDATE_STOP=first); c.check('TEST: stopped' in c.err(), 'the stop never came')
    if first == 2 and half: os.remove(c.side + '/FFDimensions.app/Contents/Resources/behave.txt')  # stopped while it unpacked: half an app
    how(c, v); t = files(c.dir); c.run(RECOMPLAUNCHER=1); c.check(files(c.dir) == t, "the launcher's start changed something"); c.check(c.said()[-2:] == [f'{v} runs', f'{v} lived'], f'launched: {c.said()[-3:]}')
    c.run(FAKE_MOST=12); c.end(v, also=OWN[how]); c.check('went back' not in ''.join(c.said()) and 'TOO OFTEN' not in ''.join(c.said()), str(c.said())[:300])
    if v < '0.9.7':  # and our next update comes in, with nothing left behind
        if v == '0.9.5': how(c, '0.9.6')
        c.run(True, FAKE_HOW='lives'); c.check(c.said()[-1] == '0.9.7 lived', f'the next update: {c.said()[-3:]}'); c.more = {}; (c.run(FAKE_HOW='lives'), c.end('0.9.7', also=OWN[how], runs=0))
    return c
for _h, _hn in ((whole_app, 'RecompLauncher'), (merged, 'Quiver')):
    for _w, _v in FROM.items():
        for _f in ('finished', 'not lived', 2, 4, 5, 7, 14):  # (10 to 12 below: they need a version that fails)
            cases[f'{_hn}, {_w}, {_f if isinstance(_f, str) else f"cut off at step {_f}"}'] = lambda n, h=_h, v=_v, f=_f: over(n, h, v, f)
        cases[f'{_hn}, {_w}, half unpacked'] = lambda n, h=_h, v=_v: over(n, h, v, 2, half=True)
def after_a_failure(n, how, v, at):  # the new one failed. Cut off on the way back; then the launcher brings a version, also the one that failed
    c = Case(n, behave='crash'); c.run(True, FAKE_NOTRY=1, FFD_TEST_UPDATE_STOP=at); c.check('TEST: stopped' in c.err(), 'the stop never came')
    how(c, v); c.run(FAKE_MOST=12); c.check('TOO OFTEN' not in ''.join(c.said()), 'round and round'); c.run(FAKE_MOST=30); w = c.whole('after'); want = v
    c.check(w == want, f'after: {w} instead of {want}: {c.said()}'); c.end(want, also=OWN[how]); return c
for _h, _hn in ((whole_app, 'RecompLauncher'), (merged, 'Quiver')):
    for _w, _v in FROM.items():
        for _a in (10, 11, 12): cases[f'{_hn}, {_w}, the way back cut off at step {_a}'] = lambda n, h=_h, v=_v, a=_a: after_a_failure(n, h, v, a)
@case
def replaced_while_its_guard_waits(n):  # the new one runs and hasn't lived; the launcher puts another version there; then the running one dies: that isn't the version to go back from
    c = Case(n, behave='wait'); p = c.run(True, wait=False); t = time.time()
    while '0.9.7 runs' not in c.said() and time.time() - t < 15: time.sleep(.05)
    whole_app(c, '0.9.8'); c.wait(p); c.check(c.whole('after') == '0.9.8', 'the way back went over it'); c.run(); c.end('0.9.8'); return c
@case
def launched_game_runs(n):  # started by the launcher: no update under its feet
    c = Case(n); p = c.run(wait=False, FAKE_STAY=4000, RECOMPLAUNCHER=1); time.sleep(1); c.run(True); c.check(f"0.9.6 can {WHY['UPDATE_SECOND_GAME']}" in c.said(), str(c.said())); c.wait(p); c.check(c.whole('after') == '0.9.6', 'after')
    c.run(True); c.end('0.9.7'); return c
@case
def note_that_cannot_be_read(n):  # nobody can tell whose it is: it stays as it is, and it must not block every later update
    c = Case(n); c.run(True, FFD_TEST_UPDATE_STOP=5); c.check(c.whole('cut') == '0.9.7', 'cut'); whole_app(c, '0.9.6'); c.old = files(c.app); open(c.side + '/note.txt', 'w').write('?'); t = files(c.side); c.run(True)
    c.check(c.said()[-1] == '0.9.7 lived', f'no update: {c.said()[-2:]}'); c.end('0.9.7', also=(os.path.basename(c.side),)); c.check(files(c.side) == t, 'touched'); return c
@case
def players_files_beside_Contents(n):  # RecompLauncher, a game imported as the app itself: {data} lies in the app, beside Contents, and an update there leaves it
    c = Case(n); os.makedirs(c.app + '/data/saves'); open(c.app + '/data/saves/save.bin', 'w').write('mine'); c.run(True); c.run()
    c.check(c.said()[-1] == '0.9.7 lived', str(c.said())); c.check(os.path.exists(c.app + '/data/saves/save.bin'), f'not in the app: {os.listdir(c.dir)}'); c.check(sorted(os.listdir(c.dir)) == ['FFDimensions.app', 'mine.sav'], f'left: {os.listdir(c.dir)}'); return c
@case
def players_files_beside_Contents_and_back(n):
    c = Case(n, behave='crash'); os.makedirs(c.app + '/data'); open(c.app + '/data/save.bin', 'w').write('mine'); c.run(True, FAKE_NOTRY=1); c.run()
    c.check(c.said()[-1] == '0.9.6 lived', str(c.said())); c.check(os.path.exists(c.app + '/data/save.bin') and sorted(os.listdir(c.dir)) == ['FFDimensions.app', 'mine.sav'], f'left: {os.listdir(c.dir)}'); return c
# ---- a hidden folder this app didn't make: somebody who can write beside the game, or an archive the player has unpacked there ----
def number(p): return os.lstat(p).st_ino
def strange(n, step, numbers, where='.', mode=0o700, also=None, link=None):  # its app would say "0.9.8 runs". Nothing of it is moved, deleted or started, and our own update still comes in
    c = Case(n); evil = f'{c.side}/{os.path.basename(c.app)}'; os.makedirs(c.side, 0o700); app(evil, '0.9.8', 'lives'); os.chmod(c.side, mode)
    if where != '.': os.rename(evil, f'{c.side}/{where}'); evil = f'{c.side}/{where}'
    P = '/Contents/MacOS/ffd'; own, his = (number(c.app), number(c.app + P)), (number(evil), number(evil + P)); a = {'none': None, 'zero': (0, 0, 0, 0), 'guessed': (own[0], 4711, own[1], 4712), 'swapped': (4711, own[0], 4712, own[1]), 'true': (his[0], own[0], his[1], own[1])}[numbers]
    v = ('0.9.8', '0.9.6') if step in ('back', 'swap', 'undo', 'lives') else ('0.9.6', '0.9.8')
    note = f'FFDimensions update\nfrom={v[0]}\nto={v[1]}\nstep={step}\nstarts=2\n' + ('' if a is None else 'apps=%d %d\nprograms=%d %d\nswaps=1\nend\n' % a)
    if link == 'note': open(os.path.dirname(c.dir) + '/note', 'w').write(note); os.symlink(os.path.dirname(c.dir) + '/note', c.side + '/note.txt')
    elif link == 'hard': open(c.dir + '/n', 'w').write(note); os.link(c.dir + '/n', c.side + '/note.txt')
    else: open(c.side + '/note.txt', 'w').write(note)
    if link == 'folder': os.rename(c.side, os.path.dirname(c.dir) + '/elsewhere'); os.symlink(os.path.dirname(c.dir) + '/elsewhere', c.side)
    see = lambda: (files(c.side + '/'), number(c.side), os.listdir(c.side + '/')); t = see(); stay = [os.path.basename(c.side)] + (['n'] if link == 'hard' else [])
    c.run(); c.run(); c.check(c.whole('started') == '0.9.6', 'another app'); c.check(c.said() == ['0.9.6 runs', '0.9.6 lived'] * 2, str(c.said())); c.check(see() == t, 'the folder was touched')
    c.run(True); c.check(c.said()[-1] == '0.9.7 lived', f'no update: {c.said()[-3:]}'); c.end('0.9.7', also=stay); c.check(see() == t, 'the folder was touched by the update'); c.check(not any('0.9.8' in l for l in c.said()), 'IT WAS STARTED'); return c
for _s in ('back', 'swap', 'undo', 'lives', 'unpack'):
    for _k in ('none', 'zero', 'guessed', 'swapped'): cases[f"a stranger's folder, step {_s}, numbers {_k}"] = lambda n, s=_s, k=_k: strange(n, s, k)
    cases[f"a stranger's folder, step {_s}, an app called going"] = lambda n, s=_s: strange(n, s, 'guessed', where='going')
# (the right numbers in it: only the owner and the kind of file are left to tell. Another account's own files can't be made here without its password; the others can)
cases["a stranger's folder others can write to"] = lambda n: strange(n, 'back', 'true', mode=0o777)
cases["a stranger's note is a link"] = lambda n: strange(n, 'back', 'true', link='note')
cases["a stranger's note has a second name"] = lambda n: strange(n, 'back', 'true', link='hard')
cases["a stranger's folder is a link"] = lambda n: strange(n, 'back', 'true', link='folder')
@case
def the_numbers_are_what_keeps_it_out(n):  # the counter-check: with everything right the way back is taken, so the cases above fail for their own reason
    try: strange(n, 'back', 'true')
    except Exception: pass
    c = Case(n + ' 2'); l = f'{WORK}/{re.sub(r"[^A-Za-z0-9]+", "-", n)}/log'; c.check('0.9.8 runs' in open(l).read(), 'even the right note did nothing'); return c
@case
def program_replaced_in_the_hidden_app(n):  # an update is really open; an archive unpacked over the hidden folder brings another program: it is never started
    c = Case(n, behave='wait'); c.run(True, FFD_TEST_UPDATE_STOP=5); p = f'{c.side}/{os.path.basename(c.app)}/Contents/MacOS/ffd'; shutil.copy(EXE['0.9.8'], p + '.x'); os.rename(p + '.x', p)
    for _ in range(3): c.run()
    c.check(not any('0.9.8' in l for l in c.said()), f'IT WAS STARTED: {c.said()}'); c.check(c.whole('after') == '0.9.7', 'after'); return c
def leftover(n, v):  # Quiver again: a file only an earlier version had stays in the app, so its signature doesn't count any more. The app starts, and the next update still comes in
    c = Case(n); merged(c, '0.9.5', extra=('Contents/Resources/only-0.9.5.txt',)); merged(c, v); c.check(subprocess.run(['codesign', '--verify', '--strict', c.app], capture_output=True).returncode != 0, 'the signature still counts')
    c.run(); c.check(c.said()[-1] == f'{v} lived', f'it does not start: {c.said()}')
    if v == '0.9.6':
        c.run(True); c.check(c.said()[-1] == '0.9.7 lived' and c.whole('after') == '0.9.7', f'no update: {c.said()[-2:]}'); c.end('0.9.7', also=('.quiver-version', 'FFDimensions 0.9.6.app'))
    return c
for _v in ('0.9.6', '0.9.7', '0.9.8'): cases[f'Quiver leaves a file of an older version, {_v}'] = lambda n, v=_v: leftover(n, v)

if PACKAGE:
    def real_package(n):
        c = Case(n, ident='com.ffdimensions.recomp'); z, v = PACKAGE; b = os.path.dirname(c.dir); shutil.rmtree(c.app); app(c.app, '0.9.6', 'lives', subprocess.run(['plutil', '-extract', 'CFBundleIdentifier', 'raw', '-', '-o', '-'], capture_output=True, text=True,
            input=zipfile.ZipFile(z).read(next(m for m in zipfile.ZipFile(z).namelist() if m.endswith('.app/Contents/Info.plist'))).decode()).stdout.strip()); c.old = files(c.app)
        c.run(FAKE_ZIP=os.path.abspath(z), FAKE_TO=v, FFD_TEST_UPDATE_STOP=4); c.check('after step 4' in c.err(), f'{c.said()} {c.err()[-300:]}'); subprocess.run(['ditto', '-x', '-k', z, b + '/ditto'], check=True)
        top = next(d for d, s, _ in os.walk(b + '/ditto') if d.endswith('.app')); new = f'{c.side}/{os.path.basename(c.app)}'
        c.check(os.path.isdir(new) and files(new) == files(top), "not what macOS' own unpacker makes of it"); c.check(subprocess.run(['codesign', '--verify', '--deep', '--strict', new], capture_output=True).returncode == 0, 'its signature'); c.whole('the old app'); return c
    cases = {'the real package': real_package}
def one(n):
    try: return n, cases[n](n).bad
    except Exception as e: return n, [repr(e)]
todo = [n for n in cases if not ONLY or any(o in n for o in ONLY)]
with ThreadPoolExecutor(6) as ex: res = list(ex.map(one, todo))
for n, bad in res: print(('FAIL ' if bad else 'PASS ') + n + (': ' + '; '.join(map(str, bad))[:600] if bad else ''))
print(f'{sum(not b for _, b in res)} of {len(res)} right'); sys.exit(any(b for _, b in res))
