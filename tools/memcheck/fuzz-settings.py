#!/usr/bin/env python3
"""fuzz-settings.py OUTDIR [SEED]: damaged settings.ini files (one per variant), for route.sh with MC_INI=<file>. Values our parsers read as numbers,
   names, lists, colours, key / pad names, paths; very long lines; missing '='; NUL and control bytes; huge, negative and non-numeric numbers."""
import os, random, sys
out = sys.argv[1]; r = random.Random(int(sys.argv[2]) if len(sys.argv) > 2 else 1)
os.makedirs(out, exist_ok=True)
base = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'fuzz-keys.txt')).read().split()
junk = ['', '-1', '0', '99999999999999999999', '-99999999999', '1e999', 'nan', 'x' * 70000, '%s%s%n', '\x01\x02\xff\xfe', '🎮', ',,,', '1,2', '999,-1,x', '../../../etc/passwd', 'C:\\x' * 400, ' ', '=', '#', 'on ', 'OFF', 'none', 'auto']
variants = []
for i in range(8):
    lines = ['settings_version=%s' % r.choice(['3', '99', '-1', 'x', ''])]
    for k in r.sample(base, min(len(base), 40)):
        lines.append(f'{k}={r.choice(junk)}')
    for _ in range(5): lines.append(r.choice(junk))
    variants.append('\n'.join(lines) + '\n')
variants.append('\n'.join('%s=%s' % (k, 'x' * 100000) for k in base[:5]) + '\n')  # long values
variants.append(('A' * 200000) + '\n')                                              # one huge line without '='
variants.append('settings_version=3\n' + ('window_width=1\n' * 5000))                 # many lines
variants.append('window_width=99999\nwindow_height=99999\nframe_rate=100000\nfield_zoom=1e9\nvolume=100000\n')
for i, v in enumerate(variants):
    open(os.path.join(out, 'ini-%02d' % i), 'w', errors='surrogateescape', newline='').write(v)
print(len(variants), 'files in', out)
