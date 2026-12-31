#!/usr/bin/env python3
"""check-recomplauncher.py SCHEMA [MANIFEST] [PACKAGE...]: RecompLauncher's file (docs/orch/RECOMPLAUNCHER-PLAN.md).

- MANIFEST (default recomplauncher.json) against SCHEMA (RecompLauncher's docs/recomplauncher.schema.json, draft-07; validate.yml fetches it
  at a pinned commit and checks its SHA-256), plus our own rules: the programs of each package, the prepare step's --rl-import, {data}.
- Each PACKAGE (a release .zip / .tar.gz; the APK carries no manifest) must hold a byte-identical copy at the top of its one folder.
Exit 0 = all good."""
import json, sys, tarfile, zipfile

import fastjsonschema


def top_copy(pkg):
    """the recomplauncher.json at the top of the package's one folder (bytes), or None"""
    if pkg.endswith(".zip"):
        z = zipfile.ZipFile(pkg)
        for n in z.namelist():
            if n.count("/") == 1 and n.endswith("/recomplauncher.json"):
                return z.read(n)
    elif pkg.endswith((".tar.gz", ".tgz")):
        with tarfile.open(pkg) as t:
            for m in t.getmembers():
                if m.isfile() and m.name.count("/") == 1 and m.name.endswith("/recomplauncher.json"):
                    return t.extractfile(m).read()
    return None


def main(a):
    if not a:
        sys.exit(__doc__)
    schema = json.load(open(a[0], encoding="utf-8"))
    mpath = a[1] if len(a) > 1 and a[1].endswith(".json") else "recomplauncher.json"
    pkgs = a[2:] if len(a) > 1 and a[1].endswith(".json") else a[1:]
    raw = open(mpath, "rb").read()
    m = json.loads(raw)
    bad = []
    try:
        fastjsonschema.compile(schema)(m)
    except fastjsonschema.JsonSchemaException as e:
        bad.append("schema: " + e.message)
    for part in ("start", "prepare"):
        progs = m.get(part, {}).get("program", [])
        for p in ("ffd.exe", "ffd", "FFDimensions.app"):  # the Windows zip, the Linux tarball, the Mac zip: each holds only its own
            if p not in progs:
                bad.append("%s.program lacks %s" % (part, p))
        if m.get(part, {}).get("env", {}).get("FFD_DATA_DIR") != "{data}":
            bad.append("%s.env.FFD_DATA_DIR is not {data} (the launcher's one writable folder)" % part)
    if m.get("start", {}).get("opens") != "game":
        bad.append("start.opens is not \"game\" (Play leads straight into the game: launcher_choose, no window before it)")
    if m.get("prepare", {}).get("args", [None])[0] != "--rl-import":
        bad.append("prepare.args must start with --rl-import (src/host/import.c import_rl)")
    for pkg in pkgs:
        c = top_copy(pkg)
        if c is None:
            bad.append("%s: no recomplauncher.json at the top" % pkg)
        elif c != raw:
            bad.append("%s: its recomplauncher.json differs from %s" % (pkg, mpath))
    for b in bad:
        print("check-recomplauncher: " + b)
    if bad:
        sys.exit(1)
    print("check-recomplauncher: %s ok%s" % (mpath, (", in %d packages" % len(pkgs)) if pkgs else ""))


if __name__ == "__main__":
    main(sys.argv[1:])
