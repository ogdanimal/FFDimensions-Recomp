#!/usr/bin/env python3
"""pathcheck-test.py: what tools/pathcheck.py lets through and what it must find (host-checks.sh runs it). The art credit is allowed word for word where it stands; the same
name anywhere else is a personal word. The name is given to the check as an extra word, so the test says the same on every machine."""
import os, subprocess, sys, tempfile, zipfile

TOOL = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "pathcheck.py")
N = "ogdanimal"
MAKERS = "Optional. Art from the 2010 game, and by %s, Jorsall1 and PowerPanda." % N
CREDIT = "                    - The sprites, monsters and icons\n                      by %s\n                    - Jorsall1\n" % N
EXE, README = "p/ffd.exe", "p/README.txt"
CASES = [  # what, file, bytes, 1 = must be found
    ("the credit: the name as a string of its own", EXE, "normal\0Normal\0%s\0items to steal\0" % N, 0),
    ("the credit: the sentence of the art page", EXE, "\0%s\0/\\.\0" % MAKERS, 0),
    ("the credit: the README's line", README, CREDIT, 0),
    ("the credit: the README's line, as Windows ends it", README, CREDIT.replace("\n", "\r\n"), 0),
    ("the update's address", EXE, "\0https://api.github.com/repos/%s/FFDimensions-Recomp/releases?per_page=20\0" % N, 0),
    ("the update's address right behind a number", EXE, "\0\1fDhttps://api.github.com/repos/%s/FFDimensions-Recomp/releases?per_page=20\0" % N, 0),
    ("the update's address right behind a word", EXE, "\0textsomehttps://api.github.com/repos/%s/FFDimensions-Recomp/releases?per_page=20\0" % N, 1),
    ("the update's address of another repository", EXE, "\0https://api.github.com/repos/%s/FFDimensions-Recomp-draft/releases?per_page=20\0" % N, 1),
    ("the update's address with more behind it", EXE, "\0https://api.github.com/repos/%s/FFDimensions-Recomp/releases?per_page=20&token=x\0" % N, 1),
    ("the update's address in another text", EXE, "\0see https://api.github.com/repos/%s/FFDimensions-Recomp/releases?per_page=20\0" % N, 1),
    ("the name in a path", EXE, "\0/srv/%s/src/ffd.c\0" % N, 1),
    ("the name in a home folder", EXE, "\0/home/%s/src/ffd.c\0" % N, 1),
    ("the name in a mail address", EXE, "\0%s@example.org\0" % N, 1),
    ("a mail address that ends with it", EXE, "\0someone+%s\0" % N, 1),
    ("the name in another sentence", EXE, "\0Built by %s.\0" % N, 1),
    ("the credit's sentence with a word more", EXE, "\0%s Built by %s.\0" % (MAKERS, N), 1),
    ("the credit next to a path with the name", EXE, "\0%s\0/srv/%s/x\0" % (MAKERS, N), 1),
    ("the name as UTF-16 text", EXE, ("\0%s\0" % N).encode("utf-16-le"), 1),
    ("the name in another line of the README", README, CREDIT + "Questions: %s\n" % N, 1),
    ("the README's line in a program", EXE, CREDIT, 1),
    ("a file with the name", "p/%s.txt" % N, "x", 1),
]
# (no Windows program from WSL: pathcheck asks powershell.exe for the account's name, once a case)
ENV = dict(os.environ, FFD_PATHCHECK_EXTRA=N, PATH=os.pathsep.join(x for x in os.environ["PATH"].split(os.pathsep) if not x.startswith("/mnt/")))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
for system in ("linux", "mac", "win"):
    f = os.path.join(ROOT, "tools", system, "README-dist.txt")
    if os.path.exists(f):
        CASES.append(("the README of %s as it is" % system, README, open(f, encoding="utf-8").read(), 0))
bad = 0
for what, path, data, want in CASES:
    with tempfile.TemporaryDirectory() as d:
        z = os.path.join(d, "t.zip")
        with zipfile.ZipFile(z, "w") as f:
            f.writestr(path, data)
        r = subprocess.run([sys.executable, TOOL, z], capture_output=True, text=True, env=ENV)
        found = r.returncode == 1 and "hit(s)" in r.stderr
        ok = found == bool(want) and (found or r.returncode == 0) and N not in r.stdout + r.stderr.replace(path, "")
        print("%s %s: %s" % ("PASS" if ok else "FAIL", what, "found" if found else "let through"))
        bad |= not ok
sys.exit(bad)
