#!/usr/bin/env bash
# Linux release tarball (docs/PLATFORM-LINUX.md):
#   tools/linux/package.sh      builds first (make), then
# -> build/dist/FFDimensions-linux-x64-<git describe>.tar.gz holding one folder of the same name:
#    ffd, libffd113.so (the 1.1.3 engine, when built), deps/fonts/, README.txt, THIRD-PARTY.txt, ffdimensions.desktop, ffdimensions.png (placeholder icon from
#    tools/mkicon.c), install-desktop-entry.sh, files.txt (the names of all of these). No game files: the tarball is checked for them and the script fails if
#    any slipped in, and ffd must not need a glibc newer than 2.34 (CMake FFD_GLIBC_COMPAT).
set -euo pipefail
cd "$(dirname "$0")/../.."
make -j"${FFD_JOBS:-$(getconf _NPROCESSORS_ONLN)}" JOBS="${FFD_JOBS:-$(getconf _NPROCESSORS_ONLN)}" TEST_HOOKS=OFF >/dev/null  # no test hooks (Fable 6.3); the next plain make turns them back on
VER=$(git describe --tags --always --dirty 2>/dev/null || echo dev)
NAME="FFDimensions-linux-x64-$VER"
DIST=build/dist
STAGE="$DIST/stage-linux/$NAME"
rm -rf "$DIST/stage-linux" "$DIST/$NAME.tar.gz"
mkdir -p "$STAGE/deps" build/icon
# the 1.1.3 engine: build/libffd113.so next to ffd (src/v113 target ffd113, copied by the ffd build), when built with dynarmic
ENGINE=; [ -f build/libffd113.so ] && grep -q ffd113_main <(nm -D build/libffd113.so 2>/dev/null) && ENGINE=build/libffd113.so
need=$(objdump -T build/ffd $ENGINE | grep -oE 'GLIBC_[0-9.]+' | sort -uV | tail -1)
if [ "$(printf '%s\n' "$need" GLIBC_2.34 | sort -V | tail -1)" != GLIBC_2.34 ]; then
    echo "ffd or its engine needs $need (> GLIBC_2.34): a new symbol version slipped in, see src/runtime/glibc_compat.c" >&2
    objdump -T build/ffd $ENGINE | grep -E 'GLIBC_2\.(3[5-9]|[4-9][0-9])' >&2
    exit 1
fi
tools/linux/check-cpu.sh build/ffd $ENGINE  # every x86-64 processor (before stripping: it goes by function names)
cp build/ffd "$STAGE/"
strip "$STAGE/ffd"
if [ -n "$ENGINE" ]; then cp "$ENGINE" "$STAGE/"; strip --strip-unneeded "$STAGE/libffd113.so"; fi
# Fable R.1: a release binary is built without the test hooks; only such a build has this string (src/runtime/testhooks.h)
for b in "$STAGE/ffd" ${ENGINE:+"$STAGE/libffd113.so"}; do
    grep -aq "this build has no test hooks (FFD_TEST_HOOKS=OFF)" "$b" || { echo "$(basename "$b") was built with the test hooks ON (FFD_TEST_HOOKS): not a release build" >&2; exit 1; }
done
tools/pack/check-version.sh "$STAGE/ffd" ${ENGINE:+"$STAGE/libffd113.so"} || exit 1  # both are the version this package is for
tools/pack/check-marker.sh "$STAGE/ffd" ${ENGINE:+"$STAGE/libffd113.so"} || exit 1  # the pixel art download: on or off, as release/pack-source.txt says
cp -r build/deps/fonts "$STAGE/deps/"
cp tools/fonts/OFL.txt tools/fonts/OFL-CJK.txt "$STAGE/deps/fonts/"   # the fonts' licences ship with them (OFL)
# no build-machine paths in the binaries (__FILE__, clang's lambda names; CMake -fmacro-prefix-map). Dawn's own CI paths (/home/runner) are not ours.
for b in "$STAGE/ffd" ${ENGINE:+"$STAGE/libffd113.so"}; do
    if strings -a "$b" | grep -E "$PWD|/home/[^/]+/" | grep -v '^/home/runner/work/' | head -5 | grep . >&2; then
        echo "build-machine paths in $b" >&2; exit 1
    fi
done
cp tools/linux/README-dist.txt "$STAGE/README.txt"
cp recomplauncher.json "$STAGE/recomplauncher.json"  # RecompLauncher reads it from the top of the tarball (docs/orch/RECOMPLAUNCHER-PLAN.md)
cp tools/linux/THIRD-PARTY.txt tools/linux/ffdimensions.desktop tools/linux/install-desktop-entry.sh "$STAGE/"
# + the 1.1.3 engine's notices only when the package has it (docs/LAUNCHER.md section 8), with the x86_64 back end's (xbyak, Zydis, Zycore)
if [ -n "$ENGINE" ]; then
    for t in tools/v113/THIRD-PARTY-v113.txt tools/v113/THIRD-PARTY-v113-x86_64.txt; do printf '\n' >> "$STAGE/THIRD-PARTY.txt"; cat "$t" >> "$STAGE/THIRD-PARTY.txt"; done
fi
if [ ! -s build/icon/icon1024.png ] || [ tools/mkicon.c -nt build/icon/icon1024.png ]; then
    cc -O2 -o build/icon/mkicon-linux tools/mkicon.c -lm
    build/icon/mkicon-linux build/deps/fonts/NotoSans-Regular.ttf build/icon/icon1024.png
fi
convert build/icon/icon1024.png -resize 256x256 "$STAGE/ffdimensions.png"
# the package's own files, files.txt too: an update takes away exactly these, and carries everything else in the folder along (src/host/update_linux.c)
(cd "$STAGE" && { find . -type f | sed 's,^\./,,'; echo files.txt; } | LC_ALL=C sort) > "$DIST/files.txt" && mv "$DIST/files.txt" "$STAGE/files.txt"
tar -C "$DIST/stage-linux" --owner=0 --group=0 --numeric-owner -czf "$DIST/$NAME.tar.gz" "$NAME"
rm -rf "$DIST/stage-linux"
# no game files: nothing from the APKs (lib, obb, raw resources, apks) and no saves
python3 - "$DIST/$NAME.tar.gz" <<'PY'
import sys, tarfile
names = [m.name for m in tarfile.open(sys.argv[1]).getmembers() if m.isfile()]
bad = [n for n in names if (n.lower().endswith(".so") and not n.endswith("/libffd113.so")) or n.lower().endswith((".obb", ".apk", ".dat", ".bin", ".ogg"))
       or "/raw/" in n or "/game/" in n or "ffd-data" in n]
allowed = {"ffd", "files.txt", "libffd113.so", "README.txt", "THIRD-PARTY.txt", "recomplauncher.json", "ffdimensions.desktop", "ffdimensions.png", "install-desktop-entry.sh",
           "deps/fonts/OFL.txt", "deps/fonts/OFL-CJK.txt"}
extra = [n for n in names if n.split("/", 1)[1] not in allowed and not n.split("/", 1)[1].startswith("deps/fonts/Noto")]
for n in names: print("  " + n)
missing = [a for a in ("ffd", "files.txt", "recomplauncher.json") if not any(n.split("/", 1)[1] == a for n in names if "/" in n)]
if bad or extra or missing: sys.exit("unexpected files in the tarball: %s, missing: %s" % (bad + extra, missing))
listed = tarfile.open(sys.argv[1]).extractfile(next(n for n in names if n.endswith("/files.txt"))).read().decode().split("\n")
if sorted(listed) != sorted([""] + [n.split("/", 1)[1] for n in names]): sys.exit("files.txt does not name exactly the files of the tarball")
print("tarball ok: %d files, no game files" % len(names))
PY
echo "ffd needs $need"
# every file's RAW bytes (ASCII + UTF-16LE; strings skips sections such as DWARF or a PE's debug directory): no build-machine paths, user
# name or e-mail local part (tools/pathcheck.py; FFD_PATHCHECK_EXTRA adds words). Fails the build.
python3 tools/pathcheck.py "$DIST/$NAME.tar.gz" || { echo "package has build-machine paths or personal names: not released" >&2; exit 1; }
ls -l "$DIST/$NAME.tar.gz"
