#!/usr/bin/env python3
"""sum.py RUN_DIR... : the sanitizer reports of runs (OUTDIR/san.*), one line per kind + top frames of our code, with the number of times seen.
   Known reports (tools/memcheck/known.txt: 'substring # reason') are marked KNOWN; exit status 1 when an unknown report or a crash exists."""
import glob, re, sys, collections, os
here = os.path.dirname(os.path.abspath(__file__))
known = []
for l in open(os.path.join(here, 'known.txt')):
    l = l.split('#')[0].strip() if not l.startswith('#') else ''
    if l: known.append(l)
bad = 0
for d in sys.argv[1:]:
    c = collections.Counter()
    for f in glob.glob(d + '/san.*'):
        txt = open(f, errors='replace').read()
        for rep in re.split(r'(?m)^(?===\d+==ERROR: AddressSanitizer)|^(?=\S+:\d+:\d+: runtime error:)', txt):
            m = re.match(r'==\d+==ERROR: AddressSanitizer: (\S+)', rep) or re.match(r'(\S+): runtime error: (.*)', rep)
            if not m: continue
            kind = m.group(1) if rep.startswith('==') else 'UB ' + m.group(0).split(': runtime error')[0].split('/')[-1] + ' ' + m.group(2)[:50]
            w = 'WRITE' if re.search(r'^WRITE', rep, re.M) else ('READ' if re.search(r'^READ', rep, re.M) else '')
            fr = re.findall(r'#(\d+) 0x[0-9a-f]+ in (\S+) (\S+)', rep)
            where = ' < '.join(n + ' ' + p.split('/')[-1] for i, n, p in fr[:3])
            key = (kind, w, where)
            c[key] += 1
    rc = open(d + '/rc').read().strip() if os.path.exists(d + '/rc') else '?'
    log = open(d + '/log', errors='replace').read() if os.path.exists(d + '/log') else ''
    crash = rc not in ('0',) or 'DEADLYSIGNAL' in log or re.search(r'^FATAL|UNIMPL', log, re.M)
    print(f'{os.path.basename(d)}: rc {rc}, {sum(c.values())} reports' + (', CRASH/FATAL' if crash else ''))
    for (kind, w, where), n in c.most_common():
        kn = [k for k in known if k in where or k in kind]
        print(f'   {n:4d} {kind} {w} {where}' + (f'   KNOWN ({kn[0]})' if kn else '')); bad += 0 if kn else 1
    if crash and not any(rc == k for k in ('0',)): bad += 1
sys.exit(1 if bad else 0)
