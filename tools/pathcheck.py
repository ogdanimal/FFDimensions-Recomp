#!/usr/bin/env python3
"""pathcheck.py PACKAGE...: no build-machine paths or personal names in a release package (W 12-11, ORCH: after the Mac debug map leak).

PACKAGE = a folder, a .zip (or .apk / .aab, also zips) or a .tar.gz. Every file is read as RAW bytes (not `strings`, which skips sections: DWARF in an ELF, the PDB path
in a PE's debug directory, the Mach-O __LINKEDIT), as ASCII/UTF-8 and as UTF-16LE text, case ignored. It looks for:
  /home/<user>/, /Users/<user>/, <drive>:\\Users\\<user> (allowed: runner, runneradmin = Dawn's CI), /mnt/<drive>/, D:\\ffd / D:/ffd,
  the repo folder, the user name (id -un) and the git e-mail's local part (git config user.email; read at run time, never written here),
  and FFD_PATHCHECK_EXTRA (more words, separated by ';').
Exit 1 with one line per hit (file, offset, text); exit 0 with a one-line summary.
"""
import io, os, re, subprocess, sys, tarfile, zipfile

ALLOWED_USERS = {"runner", "runneradmin"}
# The public repository's own address is public by design (ORCH 12-13): the RecompLauncher "repo" value and the credit links. Allowed only
# right after "github.com/" or a quote, and never followed by more name characters: the private "...-Recomp-draft" and a local path such as
# /home/<login>/FFDimensions-Recomp/ are still reported. The bare login anywhere else is still a personal word.
PUBLIC_REPO = re.compile(r'(?:github\.com/|(?<="))ogdanimal/FFDimensions-Recomp(?![A-Za-z0-9_-])(?:/(?:issues|releases)(?:/[A-Za-z0-9._-]+)*)?', re.I)
# The one address the update asks (src/host/update_job.c), whole, as a string by itself
# (a number may stand right before it in the program, without a 0 between them: at most 3 of its bytes may look like letters; any text before the address is still found)
UPDATE_LIST = re.compile(r'(?:(?<=[^ -~])|(?<=[^ -~][ -~])|(?<=[^ -~][ -~]{2})|(?<=[^ -~][ -~]{3}))https://api\.github\.com/repos/ogdanimal/FFDimensions-Recomp/releases\?per_page=20(?=\0)')

# The art credit is public by design (owner 12-27, in every release since 0.9.3.1). Allowed is exactly that and nothing around it: in a program the name as a whole
# string by itself (artsets.c artset_say) or in the one sentence of artflow.c MAKERS, from its first to its last byte; in README.txt its own line of the credits.
# In a path, in a mail address or in any other text the name is still a personal word (tools/ci/pathcheck-test.py)
CREDIT = re.compile(r'(?<=\0)(?:Optional\. Art from the 2010 game, and by ogdanimal, Jorsall1 and PowerPanda\.|ogdanimal)(?=\0)')
CREDIT_README = re.compile(r'(?<=\n) {22}by ogdanimal(?=\r?\n {20}- Jorsall1)')


def words():
    w = set()
    try:
        w.add(subprocess.run(["id", "-un"], capture_output=True, text=True).stdout.strip())
    except OSError:
        pass
    try:
        mail = subprocess.run(["git", "config", "user.email"], capture_output=True, text=True).stdout.strip()
        if "@" in mail:
            local = mail.split("@")[0]
            w.add(local)
            w.update(local.split("+")[1:])  # GitHub noreply: <id>+<login>
    except OSError:
        pass
    try:  # git user.name, whole and by part (Fable review 5.4)
        name = subprocess.run(["git", "config", "user.name"], capture_output=True, text=True).stdout.strip()
        if name:
            w.add(name)
            w.update(name.split())
    except OSError:
        pass
    try:  # the Windows account name (WSL builds): read at run time, never written anywhere
        win = subprocess.run(["powershell.exe", "-NoProfile", "-Command", "$env:USERNAME"], capture_output=True, text=True, timeout=30).stdout.strip()
        if win:
            w.add(win)
    except (OSError, subprocess.SubprocessError):
        pass
    w.update(x for x in os.environ.get("FFD_PATHCHECK_EXTRA", "").split(";"))
    # CI runners' accounts (runner, runneradmin) are not personal: the repo path pattern still catches a build path in a binary
    return sorted(x for x in w if len(x) >= 3 and x.lower() not in ALLOWED_USERS)


WORDS = None


def personal(text):
    """a matched text that contains a personal word is reported as <personal word>, never printed"""
    t = text.lower()
    return any(x.lower() in t for x in WORDS or ())


def build_regex():
    repo = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    parts = [r"/home/([A-Za-z0-9_.-]+)/", r"/Users/([A-Za-z0-9_. -]+)/", r"[A-Za-z]:[\\/]Users[\\/]([A-Za-z0-9_. -]+)",
             r"/mnt/[a-z]/", r"[Dd]:[\\/]ffd", re.escape(repo)]
    parts += [re.escape(x) for x in words()]
    return re.compile("|".join("(?:%s)" % p for p in parts), re.I)


UTF16 = re.compile(rb"(?:[\x20-\x7e]\x00){4,}")


def scan(name, data, rx, hits):
    texts = [(0, data.decode("latin-1"))]
    texts += [(m.start(), m.group().decode("utf-16-le")) for m in UTF16.finditer(data)]
    for base, t in texts:
        t = PUBLIC_REPO.sub(lambda m: " " * len(m.group()), t)  # same length: offsets stay right
        t = UPDATE_LIST.sub(lambda m: " " * len(m.group()), t)
        t = (CREDIT_README if re.search(r"[:/]README\.txt$", name) else CREDIT).sub(lambda m: " " * len(m.group()), t)
        for m in rx.finditer(t):
            user = next((g for g in m.groups() if g), None)
            if user and user.strip().lower() in ALLOWED_USERS:
                continue
            off = base + (m.start() if base == 0 else m.start() * 2)
            ctx = t[max(0, m.start() - 20):m.end() + 40].replace("\n", " ")
            if personal(m.group()):
                ctx = "<personal word>"
            hits.append("%s @%#x: %r" % (name, off, "".join(c if 32 <= ord(c) < 127 else "." for c in ctx)))


def files(pkg):
    if os.path.isdir(pkg):
        for d, _, fs in os.walk(pkg):
            for f in fs:
                p = os.path.join(d, f)
                with open(p, "rb") as fh:
                    yield os.path.relpath(p, pkg), fh.read()
    elif pkg.endswith((".zip", ".apk", ".aab")):
        z = zipfile.ZipFile(pkg)
        yield "(zip comment)", z.comment  # review 5.3: the archive's own text fields too
        for i in z.infolist():
            if i.comment:
                yield "(comment of %s)" % i.filename, i.comment
            yield "(name)", i.filename.encode()
            if not i.filename.endswith("/"):
                yield i.filename, z.read(i)
    else:
        with tarfile.open(pkg) as t:
            for m in t.getmembers():
                yield "(owner of %s)" % m.name, ("%s %s" % (m.uname, m.gname)).encode()  # review 5.3: names, not only file bytes
                if m.uname not in ("", "root") or m.gname not in ("", "root"):
                    yield "(owner name of %s)" % m.name, b"/home/" + m.uname.encode() + b"/"  # any user name here is reported
                yield "(name)", m.name.encode()
                if m.isfile():
                    yield m.name, t.extractfile(m).read()


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    global WORDS
    WORDS = words()
    rx = build_regex()
    hits, n, size = [], 0, 0
    for pkg in sys.argv[1:]:
        for name, data in files(pkg):
            n += 1
            size += len(data)
            scan("%s:%s" % (os.path.basename(pkg.rstrip("/")), name), data, rx, hits)
    if hits:
        print("pathcheck: %d hit(s):" % len(hits), file=sys.stderr)
        for h in hits[:40]:
            print("  " + h, file=sys.stderr)
        sys.exit(1)
    print("pathcheck: %d files, %.1f MB raw bytes (ASCII + UTF-16LE), no build-machine paths or personal names (%d words checked)"
          % (n, size / 1e6, len(WORDS)))


main()
