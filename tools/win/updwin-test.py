#!/usr/bin/env python3
"""The update on Windows (src/host/update_win.c), with a stand-in for the game (updwin-fake.c): the way there, the way back, and a stop after EVERY step.
   updwin-test.py FAKE96.exe FAKE97.exe WORKFOLDER STARTER.exe [NAME ...]     from WSL or on Windows; WORKFOLDER is new and on a Windows drive
   The programs (fake8.exe lies beside fake7.exe): updwin-build.bat (STARTER = quiet-run.exe)
After each case: what a player starts is ONE whole version, everything of the other one is gone in the end, and the player's own files are untouched."""
import os, shutil, struct, subprocess, sys, zipfile, zlib, hashlib
from concurrent.futures import ThreadPoolExecutor
E6, E7, WORK, STARTER = sys.argv[1:5]; ONLY = sys.argv[5:]
exe = {'0.9.6': open(E6, 'rb').read(), '0.9.7': open(E7, 'rb').read()}
exe['0.9.8'] = open(os.path.join(os.path.dirname(E7), 'fake8.exe'), 'rb').read()  # (what comes after ours)
NT = os.name == 'nt'
win = lambda p: os.path.abspath(p) if NT else subprocess.run(['wslpath', '-w', p], capture_output=True, text=True, check=True).stdout.strip()

import re
WHY = {n: i for i, n in enumerate(re.findall(r'UPDATE_\w+', re.sub(r'/\*.*?\*/', '', re.search(r'UPDATE_FINE,.*?\} update_why_t', open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../src/host/update.h')).read(), re.S).group(0), flags=re.S)))}
def parts(v, behave):  # a version's folder, as package.sh makes it
    d = {f'ffd-{v}.manifest': f'<assembly><assemblyIdentity name="ffd-{v}"/></assembly>\n'.encode(), 'SDL3.dll': (v * 9000).encode(), 'behave.txt': behave.encode(),
         'deps/fonts/NotoSans-Regular.ttf': os.urandom(3000) if v == '0.9.7' else b'old' * 999, 'deps/fonts/OFL.txt': b'OFL ' + v.encode()}
    d['files.txt'] = (f'ffd-{v}\n' + ''.join(n + '\n' for n in sorted(d))).encode()
    return d
def package(v, behave='lives', program=None):
    d = {'ffd.exe': program or exe[v], 'README.txt': b'readme ' + v.encode(), 'THIRD-PARTY.txt': b'third ' + v.encode(), 'recomplauncher.json': b'{"version": "' + v.encode() + b'"}'}
    d.update({f'ffd-{v}/{n}': b for n, b in parts(v, behave).items()})
    return d
def zipped(path, files, top='FFDimensions-windows-x64-v0.9.7', after=None):
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED) as z:
        for n, b in files.items(): z.writestr(zipfile.ZipInfo(f'{top}/{n}', (2026, 12, 29, 12, 0, 0)), b, zipfile.ZIP_DEFLATED)
    if after:
        b = bytearray(open(path, 'rb').read()); r = after(b); open(path, 'wb').write(b if r is None else r)
MINE = {'saves/mine.sav': b'my save', 'ffd-0.9.6/note of mine.txt': b'mine too', 'my list.txt': b'x', 'deps/fonts/old.ttf': b'from 0.9.5.1', 'SDL3.dll': b'junk'}

class Case:
    def __init__(s, name, behave='lives', program=None, own='lives', mine=False, after=None, change=None, top='FFDimensions-windows-x64-v0.9.7'):
        s.name, s.dir, s.bad = name, os.path.join(WORK, name.replace(' ', '-')), []
        os.makedirs(s.dir); s.log = os.path.join(WORK, name.replace(' ', '-') + '.log'); s.zip = os.path.join(WORK, name.replace(' ', '-') + '.zip')
        s.mine = MINE if mine else {}
        s.old, s.new = package('0.9.6', own), package('0.9.7', behave, program); s.known = {'0.9.6': s.old, '0.9.7': s.new}
        for n, b in {**s.old, **s.mine}.items(): s.put(n, b)
        z = dict(s.new)
        if change: change(z)
        zipped(s.zip, z, top, after)
    def put(s, n, b):
        p = os.path.join(s.dir, n); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, 'wb').write(b)
    def run(s, update=False, wait=True, **env):
        e = {**os.environ, 'FAKE_LOG': win(WORK) + '\\' + os.path.basename(s.log), **{k: str(v) for k, v in env.items()}}
        if update: e['FAKE_ZIP'] = win(s.zip)
        names = [k for k in e if k.startswith(('FAKE_', 'FFD_'))]; e['WSLENV'] = ':'.join(names)
        p = subprocess.Popen([STARTER, '-limit', '40', win(s.dir) + '\\ffd.exe'], env=e, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=open(s.log + '.err', 'ab'))
        return p.wait(60) if wait else p
    def said(s): return open(s.log).read().split('\n')[:-1] if os.path.exists(s.log) else []
    def check(s, ok, what):
        if not ok: s.bad.append(what)
    def have(s, n, b): p = os.path.join(s.dir, n); return os.path.isfile(p) and open(p, 'rb').read() == b
    def whole(s, when):  # what a player starts now has all its files. Returns its version
        v = [v for v, f in s.known.items() if s.have('ffd.exe', f['ffd.exe'])]
        s.check(len(v) == 1, f'{when}: no whole ffd.exe')
        if not v: return None
        f = s.known[v[0]]
        lost = [n for n, b in f.items() if n.startswith('ffd-') and not s.have(n, b)]
        s.check(not lost, f'{when}: {v[0]} lacks {lost}')
        s.check(all(s.have(n, b) for n, b in s.mine.items()), f"{when}: a player's file is gone")
        return v[0]
    def texts(s, version, when):  # what tells the player, or a launcher, which version this is
        wrong = [n for n in ('README.txt', 'THIRD-PARTY.txt', 'recomplauncher.json') if not s.have(n, s.known[version][n])]
        s.check(not wrong, f'{when}: {wrong} not of {version}')
    def end(s, version, runs=2, stays=()):  # some ordinary starts later: one version, nothing left over
        for _ in range(runs): s.run()
        v = s.whole('end'); s.check(v == version, f'end: {v} instead of {version}')
        f = s.known[version]
        want = {n for n in f if n.startswith('ffd')} | set(s.mine) | set(stays)
        got = {os.path.relpath(os.path.join(d, x), s.dir).replace(os.sep, '/') for d, _, fs in os.walk(s.dir) for x in fs} - {'README.txt', 'THIRD-PARTY.txt', 'recomplauncher.json'}
        s.check(got == want, f'end: too much {sorted(got - want)}, missing {sorted(want - got)}')
        empty = [d for d, ds, fs in os.walk(s.dir) if not ds and not fs]; s.check(not empty, f'end: empty folders {empty}')
        s.texts(version, 'end')
        s.check(s.said()[-1:] in ([f'{version} lived'], [f'{version} runs']), f'end: last words {s.said()[-3:]}')

cases = {}
def case(f): cases[f.__name__.replace('_', ' ')] = f; return f
@case
def good(n): c = Case(n, mine=True); r = c.run(True); c.check(r == 0 and c.whole('after') == '0.9.7', f'code {r}'); c.check(c.said() == ['0.9.6 runs', '0.9.7 runs', '0.9.7 lived'][:0] or '0.9.7 lived' in c.said(), 'said'); c.end('0.9.7'); return c
for _i in range(1, 16):
    def stop(n, i=_i):
        c = Case(n, behave='crash' if i in (10, 11, 12) else 'lives', mine=True); c.run(True, FFD_TEST_UPDATE_STOP=i)
        v = c.whole('after the stop'); c.check(v == ('0.9.6' if i < 7 or i in (11, 12) else '0.9.7'), f'after the stop: {v}')
        if i == 13: c.run(FFD_TEST_UPDATE_STOP=13); c.whole('second stop')
        c.check(any('TEST: stopped' in l for l in open(c.log + '.err', errors='replace')), 'the stop never came')
        c.run(); c.whole('one start later'); c.end('0.9.6' if i < 7 or i in (10, 11, 12) else '0.9.7'); return c
    cases[f'stop after step {_i}'] = stop
def goes_back(n, **k):
    env = k.pop('env', {}); c = Case(n, mine=True, **k); c.run(True, FAKE_NOTRY=1, **env); v = c.whole('after'); c.check(v == '0.9.6', f'after: {v}')
    c.check('0.9.6 runs, went back' in c.said(), f'no word of going back: {c.said()}'); c.check(sum('went back' in l for l in c.said()) == 1, 'said twice'); c.end('0.9.6'); return c
cases['new one crashes'] = lambda n: goes_back(n, behave='crash')
cases['new one ends with 3'] = lambda n: goes_back(n, behave='exit3')
cases['new one is no program'] = lambda n: goes_back(n, program=b'garbage' * 1000)
cases['new one is cut off'] = lambda n: goes_back(n, program=exe['0.9.7'][:60000])
cases['new one lacks a DLL'] = lambda n: goes_back(n, program=exe['0.9.7'].replace(b'USER32.dll', b'USERNO.dll'))
@case
def the_one_step_refused(n):  # nothing has changed: no way back, a reason for the next start
    c = Case(n, mine=True); c.run(True, FFD_TEST_UPDATE_REFUSE=1); c.check(c.whole('after') == '0.9.6' and f"0.9.6 stays {WHY['UPDATE_NOT_SWAPPED']}" in c.said(), str(c.said()))
    c.end('0.9.6'); c.check(not any('went back' in l for l in c.said()), str(c.said())); return c
@case
def the_texts_wait_for_the_new_one(n):  # until it lives they are the old version's: whoever goes back has them still
    c = Case(n, behave='closing'); c.run(True); c.check(c.whole('closed') == '0.9.7', 'closed'); c.texts('0.9.6', 'not proven yet'); c.run(FAKE_HOW='lives'); c.texts('0.9.7', 'proven'); c.check(not os.path.exists(c.dir + '/update-new'), 'update-new stays')
    for _ in range(2): c.run(FAKE_HOW='lives')
    c.end('0.9.7', runs=0); return c
@case
def a_text_is_held(n):  # README.txt is open somewhere when the new version lives: the next start brings it in
    c = Case(n); p = subprocess.Popen(['powershell.exe', '-NoProfile', '-Command', f"$f=[IO.File]::Open('{win(c.dir)}\\README.txt','Open','Read','Read'); 'open'; Start-Sleep 4"], stdout=subprocess.PIPE, stdin=subprocess.DEVNULL)
    p.stdout.readline(); c.run(True); c.check(c.whole('after') == '0.9.7', 'after'); c.check(c.have('README.txt', c.old['README.txt']), 'it was not held'); p.wait(60); c.end('0.9.7'); return c
@case
def the_note_that_it_lives_fails_once(n):  # the disk is full for a moment: asked again in the same run
    c = Case(n); c.run(True, FAKE_BLOCK=1); note = open(c.dir + '/ffd-update.txt').read(); c.check('step=lives' in note, note); c.check('0.9.7 block works' in c.said(), 'never blocked'); c.end('0.9.7'); return c
@case
def names_like_our_tries(n):  # only what this very try has made is taken away again
    c = Case(n); c.mine = {f: b'mine' for f in ('ffd-update.try1', 'ffd-update.try2')}
    for f, b in c.mine.items(): c.put(f, b)
    c.run(True); c.check(c.whole('after') == '0.9.7', 'after'); c.end('0.9.7'); return c
def strange(n, files):  # a folder with exactly the new version's name, but not ours: all of it stays, its program too
    c = Case(n)
    for f, b in files.items(): c.put('ffd-0.9.7/' + f, b)
    c.run(True); c.check(c.whole('after') == '0.9.7', f'after: {c.said()}'); c.mine = {'ffd-0.9.7.kept1/' + f: b for f, b in files.items()}; c.end('0.9.7'); return c
cases['strange folder, its own manifest'] = lambda n: strange(n, {'ffd.exe': b'somebody else', 'ffd-0.9.7.manifest': b'<assemblyIdentity name="other"/>'})
cases['strange folder, its own list'] = lambda n: strange(n, {'ffd.exe': b'somebody else', 'files.txt': b'other\na.txt\n'})
cases['strange folder, neither'] = lambda n: strange(n, {'ffd.exe': b'somebody else', 'a.txt': b'a'})
def library(n, dll, good):  # the new version's own check loads the 1.1.3 engine and asks for what the launcher needs
    b = open(os.path.join(os.path.dirname(E7), dll), 'rb').read(); c = Case(n, change=lambda z: z.update({'ffd-0.9.7/ffd113.dll': b, 'ffd-0.9.7/files.txt': z['ffd-0.9.7/files.txt'] + b'ffd113.dll\n'}))
    c.new['ffd-0.9.7/ffd113.dll'] = b; c.new['ffd-0.9.7/files.txt'] += b'ffd113.dll\n'; c.run(True)
    if good: c.check(c.whole('after') == '0.9.7', f'after: {c.said()}'); c.end('0.9.7')
    else: c.check(c.whole('after') == '0.9.6' and f"0.9.6 try {WHY['UPDATE_NOT_PASSED']}" in c.said(), str(c.said())); c.end('0.9.6')
    return c
cases['library with both functions'] = lambda n: library(n, 'both.dll', 1)
cases['library without set_import'] = lambda n: library(n, 'main.dll', 0)
BOX = 'a message box'
def bounded(c, version, env={}, starts=6, boxes=0, **k):  # started again and again: at most one change to the new one and one back, each start ends, at most one box
    was = open(c.dir + '/ffd.exe', 'rb').read(); changes = 0; t = len([l for l in c.said() if ' runs' in l])
    for i in range(starts):
        r = c.run(**env); c.check(r != 98, f'start {i} never ended'); now = open(c.dir + '/ffd.exe', 'rb').read(); changes += now != was; was = now
    c.check(changes <= 1, f'{changes} changes'); runs = len([l for l in c.said() if ' runs' in l]) - t; c.check(runs <= starts + 1, f'{runs} games in {starts} starts')
    n = sum(BOX in l for l in c.said()); c.check(n == boxes, f'{n} boxes'); c.check(was == c.known[version]['ffd.exe'], f'not {version} in the end'); c.check(not os.path.exists(c.dir + '/ffd-update.txt') or version == '0.9.7', 'the note stays')
@case
def both_versions_crash(n): c = Case(n, behave='crash', own='crash'); c.run(True, FAKE_HOW='crash', FFD_TEST_UPDATE_STOP=8); bounded(c, '0.9.6'); return c
@case
def the_second_name_is_the_new_version_too(n):  # a launcher cut off in the middle: what should be the old program isn't
    c = Case(n, behave='crash'); c.run(True, FFD_TEST_UPDATE_STOP=8); os.remove(c.dir + '/ffd-0.9.6/ffd.exe'); c.put('ffd-0.9.6/ffd.exe', c.new['ffd.exe']); bounded(c, '0.9.7', boxes=1); return c
@case
def the_library_is_another_version(n):  # the 1.1.3 library of the old version in the new one's folder: it never says "lives" for the new one. Each start ends hard
    c = Case(n, behave='wait'); c.run(True, FFD_TEST_UPDATE_STOP=8); c.put('ffd-0.9.7/ffd113.dll', b'old'); bounded(c, '0.9.6', {'FAKE_HOW': 'crash'}); return c
@case
def the_note_cannot_be_written(n):  # then nothing is changed at all, however often it is started
    c = Case(n, behave='crash'); c.run(True, FFD_TEST_UPDATE_STOP=8); os.mkdir(c.dir + '/ffd-update.tmp'); open(c.dir + '/ffd-update.tmp/x', 'w').close(); bounded(c, '0.9.7', starts=4, boxes=4); return c
@case
def the_way_back_is_refused(n):  # tried twice, then the new one starts without a guard
    c = Case(n, behave='crash'); c.run(True, FFD_TEST_UPDATE_STOP=8); bounded(c, '0.9.7', {'FFD_TEST_UPDATE_REFUSE': 1}, boxes=2); return c
@case
def the_way_back_is_cut_off_twice(n):
    c = Case(n, behave='crash'); c.run(True, FFD_TEST_UPDATE_STOP=10); c.run(FFD_TEST_UPDATE_STOP=10); c.check(c.whole('cut off') == '0.9.7', 'cut off'); bounded(c, '0.9.7'); return c
@case
def closed_properly(n):
    c = Case(n, behave='closing'); c.run(True)
    for i in range(3): c.check(c.whole(f'close {i}') == '0.9.7', f'close {i}: went back'); c.run()
    c.check(not any('went back' in l for l in c.said()), 'went back'); return c
@case
def lives_then_crashes(n):  # no way back any more, and the guard's own code never reads as "go on" (it would open a second game)
    c = Case(n, behave='later'); r = c.run(True); c.check(c.whole('after') == '0.9.7', 'went back'); c.check(c.said().count('0.9.6 runs') == 1 and c.said().count('0.9.7 runs') == 1, str(c.said())); c.check(r == 1, f'code {r}'); return c
@case
def killed_twice(n):
    c = Case(n, behave='wait'); c.run(True, FFD_TEST_UPDATE_STOP=8); c.check(c.whole('first') == '0.9.7', 'first')
    c.run(FFD_TEST_UPDATE_STOP=9); c.check(c.whole('second') == '0.9.7', 'the first unknown end is allowed')
    k = c.said().count('0.9.7 runs'); c.run(); c.check(c.whole('third') == '0.9.6', 'twice in a row: back'); c.check(c.said().count('0.9.7 runs') == k, f'started once more: {c.said()}'); c.end('0.9.6'); return c
def refused(n, want, env={}, before=None, **k):
    c = Case(n, mine=True, **k)
    if before: before(c)
    r = c.run(True, **env); c.check(any(l.startswith('0.9.6 ' + want) for l in c.said()), f'wanted "{want}", said {c.said()}, code {r}')
    c.check(c.whole('after') == '0.9.6', 'after'); c.check(not os.path.exists(c.dir + '/update-new'), 'update-new stays'); return c
def simple(name, want, **k): cases[name] = lambda n: (lambda c: (c.end('0.9.6'), c)[1])(refused(n, want, **k))
def flip(b, sig, off, val, size='<H'): i = b.index(sig); struct.pack_into(size, b, i + off, val)
C = b'PK\1\2'
def junk(name, **k): simple('zip, ' + name, f"unpack {WHY['UPDATE_WRONG_FILE']}", **k)
junk('dot dot', change=lambda z: z.update({'ffd-0.9.7/../../out.txt': b'x'}))
junk('full path', change=lambda z: z.update({'ffd-0.9.7//c.txt': b'x'}))
junk('backslash', change=lambda z: z.update({'ffd-0.9.7/a_b.txt': b'x'}), after=lambda b: b.replace(b'a_b.txt', b'a\\b.txt'))  # (Python on Windows would turn it round)
junk('drive', change=lambda z: z.update({'ffd-0.9.7/c:x.txt': b'x'}))
junk('device', change=lambda z: z.update({'ffd-0.9.7/con.txt': b'x'}))
junk('stream', change=lambda z: z.update({'ffd-0.9.7/a.txt:b': b'x'}))
junk('same name in other letters', change=lambda z: z.update({'ffd-0.9.7/sdl3.DLL': b'x'}))
junk('a file that is a folder, too', change=lambda z: z.update({'ffd-0.9.7/sdl3.dll/x.txt': b'x'}))
junk('another folder', change=lambda z: z.update({'saves/mine.sav': b'x'}))
junk('our list', change=lambda z: z.update({'List.txt': b'x'}))
junk('another version', change=lambda z: [z.__setitem__(k.replace('0.9.7', '0.9.8'), z.pop(k)) for k in list(z) if '0.9.7/' in k])
junk('no program', change=lambda z: z.pop('ffd.exe'))
junk('no files.txt', change=lambda z: z.pop('ffd-0.9.7/files.txt'))
junk('no manifest', change=lambda z: z.pop('ffd-0.9.7/ffd-0.9.7.manifest'))
junk('too many files', change=lambda z: z.update({f'ffd-0.9.7/f{i}.txt': b'x' for i in range(220)}))
junk('a link', after=lambda b: flip(b, C, 40, 0xA1FF))
junk('locked with a password', after=lambda b: flip(b, C, 8, 1))
junk('another way of packing', after=lambda b: flip(b, C, 10, 12))
junk('wrong checksum', after=lambda b: flip(b, C, 16, 1234567, '<I'))
junk('size too small', after=lambda b: flip(b, C, 24, 100, '<I'))
junk('size too large', after=lambda b: flip(b, C, 24, 0x7fffffff, '<I'))
junk('data outside', after=lambda b: flip(b, C, 42, 0x7ffffff0, '<I'))
junk('cut off', after=lambda b: b[:-200])
junk('something behind it', after=lambda b: b + b'x')
junk('one bit in the data', after=lambda b: b.__setitem__(20000, b[20000] ^ 4))
junk('empty', after=lambda b: b'')
junk('two folders on top', after=lambda b: b.replace(b'FFDimensions-windows-x64-v0.9.7/README', b'FFDimensions-windows-x64-v0.9.8/README'))
simple('cancelled', f"unpack {WHY['UPDATE_BROKEN_OFF']}", env={'FAKE_CANCEL': 1})
simple('own check says no', f"try {WHY['UPDATE_NOT_PASSED']}", behave='badcheck')
simple('no program, seen by the check', f"try {WHY['UPDATE_REFUSED']}", program=b'garbage' * 1000)
simple('drive without second names', f"can {WHY['UPDATE_DRIVE']}", env={'FFD_TEST_UPDATE_NOLINK': 1})
@case
def update_new_of_a_player(n):
    c = refused(n + ' ', 'unpack', before=None) if False else Case(n, mine=False); c.mine = {'update-new/mine.txt': b'mine'}; c.put('update-new/mine.txt', b'mine')
    c.run(True); c.check(f"0.9.6 can {WHY['UPDATE_LEFTOVERS']}" in c.said(), str(c.said())); c.end('0.9.6'); return c
@case
def leftover_folder(n):  # a half ffd-0.9.7 of ours is there, and something of the player's in it
    c = Case(n); left = parts('0.9.7', 'crash'); left.pop('SDL3.dll')
    for k, b in left.items(): c.put('ffd-0.9.7/' + k, b)
    c.put('ffd-0.9.7/mine.txt', b'mine'); c.run(True); c.check(c.whole('after') == '0.9.7', 'after')
    c.check(c.have('ffd-0.9.7.kept1/mine.txt', b'mine'), "the player's file isn't kept"); c.mine = {'ffd-0.9.7.kept1/mine.txt': b'mine'}; c.end('0.9.7'); return c
@case
def link_in_the_old_folder(n):  # ffd-0.9.6\deps leads elsewhere: nothing there is taken away
    c = Case(n); import shutil; shutil.rmtree(c.dir + '/ffd-0.9.6/deps'); away = c.dir + '-away'
    for k, b in c.old.items():
        if '/deps/' in k: p = os.path.join(away, k.split('/deps/')[1]); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, 'wb').write(b)
    subprocess.run(['cmd.exe', '/d', '/c', 'mklink', '/J', win(c.dir) + '\\ffd-0.9.6\\deps', win(away)], cwd=WORK, stdout=subprocess.DEVNULL, check=True)
    c.run(True); c.run(); c.run(); c.check(c.whole('after') == '0.9.7', 'after')
    c.check(all(os.path.isfile(os.path.join(away, k.split('/deps/')[1])) for k in c.old if '/deps/' in k), 'files behind the link are gone'); return c
@case
def second_game(n):  # an old one still runs while the new one lives and starts again: its folder stays until it ends
    c = Case(n); p = c.run(wait=False, FAKE_STAY=9000); import time; time.sleep(1.5); c.run(True); c.check(c.whole('after') == '0.9.7', 'after'); c.run()
    c.check(all(c.have(k, b) for k, b in c.old.items() if k.startswith('ffd-')), 'the running old one lost its files'); p.wait(60); c.end('0.9.7'); return c
@case
def no_right_to_write(n):
    c = Case(n); w = win(c.dir); subprocess.run(['icacls.exe', w, '/deny', '*S-1-1-0:(WD,AD)'], stdout=subprocess.DEVNULL, check=True)
    try: c.run(True)
    finally: subprocess.run(['icacls.exe', w, '/remove:d', '*S-1-1-0'], stdout=subprocess.DEVNULL, check=True)
    c.check(c.said() == ['0.9.6 runs', f"0.9.6 can {WHY['UPDATE_NO_RIGHTS']}"], str(c.said())); c.end('0.9.6'); return c
@case
def file_in_use_while_clearing(n):  # somebody reads a file of the old folder: it goes with a later start, the rest and the list in the right order
    c = Case(n); c.run(True); p = subprocess.Popen(['powershell.exe', '-NoProfile', '-Command', f"$f=[IO.File]::Open('{win(c.dir)}\\ffd-0.9.6\\deps\\fonts\\OFL.txt','Open','Read','None'); 'open'; Start-Sleep 5"], stdout=subprocess.PIPE, stdin=subprocess.DEVNULL)
    p.stdout.readline(); c.run(); c.check(c.whole('after') == '0.9.7', 'after'); c.check(os.path.exists(c.dir + '/ffd-0.9.6/files.txt'), 'the list went before the file'); p.wait(60); c.end('0.9.7'); return c
@case
def looks_while_watched(n):  # its own guard, who holds the lock, is no second game
    c = Case(n); c.run(True, FAKE_LOOK=1); c.check(f"0.9.7 can {WHY['UPDATE_FINE']}" in c.said(), str(c.said())); c.end('0.9.7'); return c
@case
def nothing_to_swap(n):
    c = Case(n); c.run(FAKE_NOTHING=1); c.check('0.9.6 swap -1, lock free' in c.said(), str(c.said())); c.end('0.9.6'); return c
@case
def started_twice_the_other_lives(n):  # the watched start ends without a word, but the player's second one has lived meanwhile
    import time
    c = Case(n, behave='wait'); p = c.run(True, wait=False); t = time.time()
    while '0.9.7 runs' not in c.said() and time.time() - t < 15: time.sleep(.05)
    c.run(FAKE_HOW='lives'); p.wait(60); c.check('0.9.7 lived' in c.said() and not any('went back' in l for l in c.said()), str(c.said())); c.check(c.whole('after') == '0.9.7', 'after')
    for _ in range(2): c.run(FAKE_HOW='lives')
    c.end('0.9.7', runs=0); return c
@case
def started_twice_already_open(n):
    c = Case(n, behave='refused'); r = c.run(True); c.check(r == 1, f'code {r}'); c.check(c.whole('after') == '0.9.7' and not any('went back' in l for l in c.said()), str(c.said()))
    for _ in range(2): c.run(FAKE_HOW='lives')
    c.end('0.9.7', runs=0); return c
@case
def the_second_start_does_not_touch_the_count(n):  # only the watched start may take its own count back: else two hard ends in a row would not lead back in time (M's find on the Mac)
    import time
    c = Case(n, behave='wait'); p = c.run(True, wait=False); t = time.time()
    while '0.9.7 runs' not in c.said() and time.time() - t < 15: time.sleep(.05)
    note = os.path.join(c.dir, 'ffd-update.txt'); count = lambda: [l.strip() for l in open(note) if l.startswith('starts=')]
    c.check(count() == ['starts=1'], f'counted: {count()}'); c.run(FAKE_HOW='refused'); c.check(count() == ['starts=1'], f'after the second start: {count()}'); p.wait(60); return c
def from_below(n, want, **env):  # an older game still runs when another one has updated: it must not touch the newer version
    import time
    c = Case(n); p = c.run(True, wait=False, FAKE_LATE=5000, **env); time.sleep(1); c.run(True); c.check(c.whole('updated') == '0.9.7', 'updated'); p.wait(60)
    c.check(f"0.9.6 {want} {WHY['UPDATE_SECOND_GAME']}" in c.said(), str(c.said())); c.check(c.whole('after') == '0.9.7', 'after'); c.end('0.9.7'); return c
cases['older game asks'] = lambda n: from_below(n, 'can')
cases['older game updates'] = lambda n: from_below(n, 'unpack', FAKE_NOCAN=1)
@case
def read_only_marks(n):  # a copy tool's marks on the program and on files of the old folder
    c = Case(n); subprocess.run(['attrib.exe', '+R', win(c.dir) + '\\*.*', '/S'], cwd=WORK, stdout=subprocess.DEVNULL, check=True)
    c.run(True); c.check(c.whole('after') == '0.9.7', 'after'); c.end('0.9.7'); return c
@case
def two_updates_at_once(n):
    c = Case(n); a = [c.run(True, wait=False) for _ in range(3)]; [p.wait(60) for p in a]; c.whole('after'); c.end('0.9.7'); return c
# RecompLauncher's own update of a game it has installed (its src-tauri/src/install.rs `dropped` and swap.rs, read 12-30): the new release's files are renamed in over the
# old ones; a file its LAST release brought and the new one hasn't goes, unless it was changed since. It knows nothing of what our update has done in between
def launcher(c, v, record=None):
    record = record or c.old; new = c.known.setdefault(v, None) or package(v); c.known[v] = new; aside = os.path.join(c.dir, '.recomplauncher-game-update')
    low = {n.lower() for n in new}; gone = [n for n in record if n.lower() not in low and os.path.isfile(os.path.join(c.dir, n))]
    for i, n in enumerate(gone + [n for n in new if os.path.exists(os.path.join(c.dir, n))]):
        os.makedirs(aside, exist_ok=True); os.replace(os.path.join(c.dir, n), os.path.join(aside, str(i)))
    for n, b in new.items(): c.put(n, b)
    shutil.rmtree(aside, ignore_errors=True)
    for d in {os.path.dirname(n) for n in gone}:  # (folders it has emptied go, too)
        while d and not os.listdir(os.path.join(c.dir, d)): os.rmdir(os.path.join(c.dir, d)); d = os.path.dirname(d)
def over_ours(n, v, again, stays, mine=True):  # a direct start in the launcher's folder has updated 0.9.6 to 0.9.7; the launcher still believes in 0.9.6
    c = Case(n, mine=mine); c.run(True); c.check(c.whole('our update') == '0.9.7', 'our update')
    if again: c.run()  # (the next start has cleared up: no note any more)
    launcher(c, v); c.check(c.whole('the launcher\'s update') == v, 'the launcher\'s update'); c.run(); c.check(c.whole('started') == v, 'started'); c.check(c.said()[-1] == f'{v} lived', c.said()[-1])
    # (the launcher took the old folder's list and manifest: with a player's file beside it nothing says any more that the program in there is ours, so it stays)
    c.end(v, stays={k for k in c.new if k.startswith('ffd-')} if stays else {'ffd-0.9.6/ffd.exe'} if mine and not again and v != '0.9.6' else ()); return c
for _v, _w in (('0.9.7', 'the same'), ('0.9.8', 'a newer'), ('0.9.6', 'an older')):
    for _a in (0, 1): cases[f'launcher puts {_w} version over ours' + (', later' if _a else '')] = lambda n, v=_v, a=_a: over_ours(n, v, a, a and v != '0.9.7')
    cases[f'launcher puts {_w} version over ours, no file of a player'] = lambda n, v=_v: over_ours(n, v, 0, 0, False)
def again_after(n, later):  # the launcher put 0.9.6 back over our 0.9.7; the player starts directly and updates once more: nothing of before is in the way
    c = Case(n, mine=True); c.run(True)
    if later: c.run()
    launcher(c, '0.9.6'); c.run(True); c.check(c.whole('once more') == '0.9.7', f'once more: {c.said()}'); c.end('0.9.7'); return c
cases['again after the launcher'] = lambda n: again_after(n, 0)
cases['again after the launcher, no note'] = lambda n: again_after(n, 1)
@case
def again_after_the_launcher_half_done(n):  # our update was cut off right after unpacking, the launcher put 0.9.6 there anew
    c = Case(n, mine=True); c.run(True, FFD_TEST_UPDATE_STOP=2); launcher(c, '0.9.6'); c.run(True); c.check(c.whole('once more') == '0.9.7', f'once more: {c.said()}'); c.end('0.9.7'); return c
@case
def launcher_took_the_old_folder(n):  # our new version hasn't lived yet, the launcher puts the same one over it and takes the old one's files away: there is no way back any more
    c = Case(n); c.run(True, FFD_TEST_UPDATE_STOP=8); launcher(c, '0.9.7'); c.check(c.whole('the launcher\'s') == '0.9.7', 'the launcher\'s')
    c.run(FFD_TEST_UPDATE_STOP=9); c.run(); c.check(c.whole('two hard ends') == '0.9.7', 'two hard ends'); c.end('0.9.7'); return c
@case
def launcher_took_the_old_folder_and_the_new_one_crashes(n):
    c = Case(n, behave='crash'); c.run(True, FFD_TEST_UPDATE_STOP=8); launcher(c, '0.9.7', c.old); bounded(c, '0.9.7', boxes=1); c.check(c.whole('after') == '0.9.7', 'after'); return c
# Quiver Launcher's update (its src-tauri/src/install.rs `merge`): file after file over ours, the folder first (NTFS gives names in their order), nothing is cleared away,
# and the first file it can't replace ends it. Its own mark keeps the old version then, so it offers the update again
def merge(c, v, files=999):
    new = c.known.get(v) or package(v); c.known[v] = new; st = c.dir + '-staging'; shutil.rmtree(st, ignore_errors=True)
    for n, b in new.items(): p = os.path.join(st, n); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, 'wb').write(b)
    e = {**os.environ, 'FAKE_LOG': win(WORK) + '\\' + os.path.basename(c.log)}; e['WSLENV'] = 'FAKE_LOG'
    return subprocess.run([STARTER, '-limit', '40', win(E6), '--merge', win(st), win(c.dir), str(files)], env=e, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=open(c.log + '.err', 'ab')).returncode
def merge_cut(n, v, note):  # cut off after every single file: a whole version starts; the next try brings the launcher's
    for k in range(len(package(v))):
        c = Case(f'{n} {k}'); c.run(True)
        if not note: c.run()
        r = merge(c, v, k); c.check(r == 7, f'{k}: not cut off, {r}'); a = c.whole(f'cut after {k}'); c.run(); b = c.whole(f'cut after {k}, started'); c.check(a == b and c.said()[-1] == f'{b} lived', f'{k}: {a}, {b}, {c.said()[-1]}')
        r = merge(c, v); c.check(r == 0, f'{k}: the second try, {r}'); c.run(); c.check(c.whole(f'{k}: second try') == v and c.said()[-1] == f'{v} lived', f'{k}: second try: {c.said()[-1]}')
        if c.bad: break
    return c
for _v, _w in (('0.9.7', 'the same'), ('0.9.8', 'a newer'), ('0.9.6', 'an older')):
    for _a in (1, 0): cases[f'merge of {_w} version cut off' + ('' if _a else ', no note')] = lambda n, v=_v, a=_a: merge_cut(n, v, a)
@case
def merge_cut_off_then_our_update(n):  # the launcher's 0.9.7 got in halfway, the player starts directly and updates to 0.9.7 with us
    for k in range(len(package('0.9.7'))):
        c = Case(f'{n} {k}'); merge(c, '0.9.7', k); was = c.whole(f'cut after {k}')
        c.run(True); c.check(c.whole(f'{k}: updated') == '0.9.7', f'{k}: updated'); c.run(); c.check(c.whole(f'{k}: again') == '0.9.7' and c.said()[-1] == '0.9.7 lived', f'{k}: {was}, {c.said()[-1]}')
        if c.bad: break
    return c
def merge_while_it_runs(n, v, holds):  # our new version is open, the old process still waits beneath it
    import time
    c = Case(n); p = c.run(True, wait=False, FAKE_STAY=6000, FAKE_HOLDS=holds); t = time.time()
    while not any('lives' in l for l in open(c.log + '.err', errors='replace')) and time.time() - t < 15: time.sleep(.05)
    time.sleep(.5); r = merge(c, v); a = c.whole('merged while it runs'); c.check(p.poll() is None, 'the game was over too soon'); p.wait(60); c.run(); b = c.whole('next start'); c.check(a == b and c.said()[-1] == f'{b} lived', f'{a}, {b}, {c.said()}')
    open(c.log + '.err', 'a').write(f'RESULT {n}: merge ends {r}, starts {a}, {[l for l in c.said() if "merge" in l]}\n')
    r = merge(c, v); c.check(r == 0, f'second try {r}'); c.run(); c.check(c.whole('second try') == v and c.said()[-1] == f'{v} lived', f'second try: {c.said()[-1]}'); return c
for _v, _w, _h in (('0.9.7', 'the same', 'ffd-0.9.7\\SDL3.dll'), ('0.9.8', 'a newer', 'ffd-0.9.7\\SDL3.dll'), ('0.9.6', 'an older', 'ffd-0.9.6\\SDL3.dll')):
    cases[f'merge of {_w} version while it runs'] = lambda n, v=_v, h=_h: merge_while_it_runs(n, v, h)
@case
def another_version_by_hand(n):  # stopped in the middle, then the player unpacks 0.9.7 over it
    c = Case(n); c.run(True, FFD_TEST_UPDATE_STOP=5)
    for k, b in c.new.items(): c.put(k, b)
    c.run(); c.end('0.9.7'); return c

os.makedirs(WORK)
def one(n):
    try: return n, cases[n](n).bad
    except Exception as e: return n, [repr(e)]
todo = [n for n in cases if not ONLY or any(o in n for o in ONLY)]
with ThreadPoolExecutor(6) as ex: res = list(ex.map(one, todo))
for n, bad in res: print(('FAIL ' if bad else 'PASS ') + n + (': ' + '; '.join(map(str, bad))[:600] if bad else ''))
print(f'{sum(not b for _, b in res)} of {len(res)} right'); sys.exit(any(b for _, b in res))
