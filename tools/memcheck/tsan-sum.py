#!/usr/bin/env python3
"""tsan-sum.py RUN_DIR... : ThreadSanitizer reports of runs (OUTDIR/san.*). Reports whose racing frames are all in the system's Vulkan driver
   (llvmpipe, created by gpu init) or the detached edge-fill thread's "thread leak" are listed as KNOWN; any other one fails (exit 1)."""
import glob, re, sys, os
bad = 0
for d in sys.argv[1:]:
    txt = ''.join(open(f, errors='replace').read() for f in glob.glob(d + '/san.*'))
    n = k = 0
    for r in re.split(r'(?m)^={10,}\n', txt):
        if 'WARNING: ThreadSanitizer' not in r: continue
        n += 1
        top = '\n'.join(l for l in r.split('\n') if re.match(r'\s+#[01] ', l))
        if 'libvulkan' in top or 'libLLVM' in top or ('thread leak' in r and 'edge_start' in r): k += 1
        else:
            bad += 1
            print(f'  NEW {os.path.basename(d)}:'); print('\n'.join(r.split('\n')[:14]))
    print(f'{os.path.basename(d)}: {n} thread reports, {k} known (the Vulkan driver\'s own, the edge thread)')
sys.exit(1 if bad else 0)
