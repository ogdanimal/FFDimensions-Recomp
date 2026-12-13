#!/usr/bin/env python3
"""refuse-game.py PACKAGE... : refuse a release package that holds anything game-shaped (CI publish step, also run by hand).

Every package (.zip, .apk / .aab / .jar, .tar.gz / .tgz / .tar.xz, .AppImage is refused as unopenable here) is unpacked in memory, nested
archives too (an APK inside a zip, a jar inside an APK, ...), and every member is checked:
  - by NAME: the game's library (libjniproxy.so), its data (*.obb, the APK splits base.apk / split_*.apk, res/raw paths), and generated
    code (funcs_*.c, functable.c, funcs.h, cov.c, a gen/ folder);
  - by CONTENT: the SHA-256 of every member against every hash in config/ffd-*.sha256 (the APKs, the extracted .so and .obb, both versions),
    and generated C by its text (a function definition `void f_XXXXXX(ctx_t *c)`), so renamed generated sources are caught too;
  - by TYPE at every depth (Fable CI review nit): a member is opened by its magic bytes, not only its name (a zip / tar / gzip / xz /
    bzip2 with any name is unpacked; a lone gzip / xz / bzip2 stream is decompressed and checked).
  - an APK may hold only the release layout (M's recompRelease listing, 12-12): lib/arm64-v8a/{libmain,libSDL3,libffd113}.so,
    assets/fonts/*.{ttf,otf,txt}, assets/THIRD-PARTY.txt, classes*.dex, res/*.png (AGP's shortened names), resources.arsc,
    AndroidManifest.xml, META-INF/com/android/build/gradle/app-metadata.properties, META-INF/version-control-info.textproto (may be
    absent), kotlin/**.kotlin_builtins; any other member is refused (a new kind of member = add it here on purpose).
An archive this script can't open (7z, rar, zstd, cab, xar, dmg, AppImage, ... by name or by magic bytes) is refused too: nothing passes
unchecked.
Exit 0 with one summary line per package, exit 1 with one line per hit.
"""
import bz2, gzip, hashlib, io, lzma, os, re, sys, tarfile, zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BAD_NAME = re.compile(
    r"(^|/)(libjniproxy\.so|base\.apk|split_[^/]*\.apk|[^/]*\.obb|funcs_\d+\.c|functable\.c|funcs\.h|cov\.c)$|(^|/)gen/|(^|/)res/raw/"
    r"|\.(jks|keystore|p12|pfx)$",  # signing keys (Fable S7 12-13)
    re.I)
ZIPS = (".zip", ".apk", ".aab", ".jar", ".aar", ".apks")
TARS = (".tar", ".tar.gz", ".tgz", ".tar.xz", ".txz", ".tar.bz2")
UNOPENABLE = (".7z", ".rar", ".dmg", ".appimage", ".zst", ".zstd", ".cab", ".msi", ".iso", ".lz", ".lzma", ".lz4", ".xar", ".pkg",
              ".deb", ".rpm", ".wim", ".squashfs", ".sqsh", ".img", ".vhd", ".vhdx", ".war", ".ear", ".arj", ".lzh", ".ace", ".z")
APK_ALLOW = re.compile(
    r"lib/arm64-v8a/(libmain|libSDL3|libffd113)\.so|assets/fonts/[^/]+\.(ttf|otf|txt)|assets/THIRD-PARTY\.txt|classes\d*\.dex"
    r"|res/[^/]+\.png|resources\.arsc|AndroidManifest\.xml"
    r"|META-INF/com/android/build/gradle/app-metadata\.properties|META-INF/version-control-info\.textproto"
    r"|kotlin/[A-Za-z0-9_/.-]+\.kotlin_builtins")
GEN_C = re.compile(rb"void f_[0-9a-f]{6}\(ctx_t \*c\)")
STREAMS = {"gz": gzip.decompress, "xz": lzma.decompress, "bz2": bz2.decompress}


def magic(data):
    """the container type by its first bytes (None: not a container this script knows)"""
    if data[:4] in (b"PK\x03\x04", b"PK\x05\x06"):
        return "zip"
    if data[257:262] == b"ustar":
        return "tar"
    for sig, k in ((b"\x1f\x8b", "gz"), (b"\xfd7zXZ\x00", "xz"), (b"BZh", "bz2"), (b"\x28\xb5\x2f\xfd", "zstd"),
                   (b"7z\xbc\xaf\x27\x1c", "7z"), (b"Rar!", "rar"), (b"MSCF", "cab"), (b"xar!", "xar")):
        if data.startswith(sig):
            return k
    return None


def game_hashes():
    h = {}
    cfg = os.path.join(ROOT, "config")
    for f in sorted(os.listdir(cfg)):
        if f.startswith("ffd-") and f.endswith(".sha256"):  # the game lists only (config/deps.sha256 = our own downloads)
            for line in open(os.path.join(cfg, f)):
                p = line.split()
                if len(p) >= 2 and re.fullmatch(r"[0-9a-f]{64}", p[0]):
                    h[p[0]] = "%s (%s)" % (p[1], f)
    if len(h) < 8:
        sys.exit("refuse-game: only %d hashes in config/ffd-*.sha256, expected the game files of both versions" % len(h))
    return h


def walk(name, data, hits, stats, depth=0):
    """name: the member's path inside the outer package (for the report); data: its bytes"""
    low = name.lower()
    stats["files"] += 1
    if BAD_NAME.search(low):
        hits.append("%s: a game or generated-code file name" % name)
    digest = hashlib.sha256(data).hexdigest()
    if digest in HASHES:
        hits.append("%s: the content of the game file %s" % (name, HASHES[digest]))
    if GEN_C.search(data):
        hits.append("%s: generated C (a `void f_XXXXXX(ctx_t *c)` definition)" % name)
    if depth > 6:
        hits.append("%s: archives nested deeper than 6 levels" % name)
        return
    kind = magic(data)
    if low.endswith(ZIPS) or kind == "zip":
        try:
            z = zipfile.ZipFile(io.BytesIO(data))
        except zipfile.BadZipFile:
            hits.append("%s: not a readable zip" % name)
            return
        stats["archives"] += 1
        apk = low.endswith(".apk")
        for m in z.infolist():
            if not m.is_dir():
                if apk and not APK_ALLOW.fullmatch(m.filename):
                    hits.append("%s/%s: not in the APK allowlist" % (name, m.filename))
                walk(name + "/" + m.filename, z.read(m), hits, stats, depth + 1)
    elif low.endswith(TARS) or kind in ("tar", "gz", "xz", "bz2"):
        try:
            t = tarfile.open(fileobj=io.BytesIO(data))
        except (tarfile.TarError, EOFError, OSError, lzma.LZMAError):
            if kind in STREAMS:  # one compressed file, not a tar: check what it holds
                try:
                    inner = STREAMS[kind](data)
                except Exception:
                    hits.append("%s: a %s stream that does not decompress" % (name, kind))
                    return
                stats["archives"] += 1
                walk(name + "|" + kind, inner, hits, stats, depth + 1)
            else:
                hits.append("%s: not a readable tar" % name)
            return
        stats["archives"] += 1
        for m in t.getmembers():
            if m.isfile():
                walk(name + "/" + m.name, t.extractfile(m).read(), hits, stats, depth + 1)
            elif not (m.isdir() or m.issym() or m.islnk()):
                hits.append("%s/%s: an unexpected tar member type" % (name, m.name))
    elif low.endswith(UNOPENABLE) or kind in ("zstd", "7z", "rar", "cab", "xar"):
        hits.append("%s: an archive this check can't open (refused: nothing passes unchecked)" % name)


HASHES = game_hashes()

if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    bad = []
    for p in sys.argv[1:]:
        hits, stats = [], {"files": 0, "archives": 0}
        walk(os.path.basename(p), open(p, "rb").read(), hits, stats)
        bad += hits
        print("%s: %d files in %d archives, %s" % (os.path.basename(p), stats["files"], stats["archives"],
                                                  "%d HITS" % len(hits) if hits else "nothing game-shaped"))
    for h in bad:
        print("  REFUSED " + h)
    sys.exit(1 if bad else 0)
