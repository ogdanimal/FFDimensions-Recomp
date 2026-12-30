#!/usr/bin/env bash
# Windows release zip, from WSL (docs/PLATFORM-WINDOWS.md "Release package"):
#   tools/win/package.sh [WINDOWS_ROOT]     default D:/ffd-build; builds first (tools/win/build.sh)
# -> <root>/dist/FFDimensions-windows-x64-<git describe>.zip holding one folder of the same name:
#    ffd.exe (icon + version resource), README.txt, THIRD-PARTY.txt, recomplauncher.json, and in ffd-<version>/: ffd113.dll (the 1.1.3 engine), SDL3.dll, webgpu_dawn.dll, dxcompiler.dll, dxil.dll,
#    the VC++ runtime DLLs (msvcp140, vcruntime140, vcruntime140_1, msvcp140_atomic_wait: Dawn's DLLs need them), deps/fonts/.
#    (THIRD-PARTY.txt: + the 1.1.3 engine's notices, tools/v113/THIRD-PARTY-v113*.txt, when it is in). No game files: the zip is checked for them and the script fails if any slipped in.
# Also runs under Git Bash on a Windows host (GitHub Actions): cygpath for wslpath; it needs objdump (binutils), python3 and
# powershell.exe on PATH there (validate.yml sets them up). FFD_CI / FFD_PREBUILT_GEN / FFD_VERSION pass through to build.sh.
set -euo pipefail
cd "$(dirname "$0")/../.."
if command -v wslpath > /dev/null 2>&1; then upath() { wslpath -u "$1"; }; wpath() { wslpath -w "$1"; }
else upath() { cygpath -u "$1"; }; wpath() { cygpath -w "$1"; }; fi
WIN_ROOT=${1:-D:/ffd-build}
ROOT=$(upath "$WIN_ROOT")
FFD_TEST_HOOKS=OFF tools/win/build.sh "$WIN_ROOT"  # no test hooks (Fable 6.3); the next build.sh turns them back on
VER=$(cat build/win/version.txt)
NAME="FFDimensions-windows-x64-$VER"
DIST="$ROOT/dist"
STAGE="$DIST/stage/$NAME"
rm -rf "$DIST/stage" "$DIST/$NAME.zip"
# everything ffd.exe needs lies in a folder per version (tools/win/ffd.exe.manifest); beside ffd.exe only what a player or RecompLauncher reads
PARTS="ffd-$(sed -n 's/^ *set(FFD_RELEASE_VERSION "\([0-9.]*\)").*/\1/p' CMakeLists.txt)"
[ -f "$ROOT/out/$PARTS/$PARTS.manifest" ] && grep -aq "name=\"$PARTS\"" "$ROOT/out/ffd.exe" || { echo "ffd.exe doesn't ask for the folder $PARTS, or it isn't built" >&2; exit 1; }
IN="$STAGE/$PARTS"
mkdir -p "$IN/deps"
# the 1.1.3 engine: ffd113.dll, built when build/third_party has dynarmic (tools/v113/fetch-dynarmic.sh). A package without it plays
# 1.2.0 only while its README describes both versions, so that needs FFD_PKG_NO_V113=1.
V113=0
if [ -f "$ROOT/out/ffd113.dll" ] && [ -f build/third_party/dynarmic/CMakeLists.txt ]; then V113=1
elif [ "${FFD_PKG_NO_V113:-0}" != 1 ]; then echo "ffd113.dll not built (run tools/v113/fetch-dynarmic.sh), or set FFD_PKG_NO_V113=1" >&2; exit 1; fi
if [ $V113 = 1 ]; then cp "$ROOT/out/ffd113.dll" "$IN/"; fi
cp "$ROOT/out/ffd.exe" "$STAGE/"
cp "$ROOT/out/SDL3.dll" "$ROOT/out/webgpu_dawn.dll" "$ROOT/out/dxcompiler.dll" "$ROOT/out/dxil.dll" "$IN/"
# Fable R.1: a release binary is built without the test hooks; only such a build has this string (src/runtime/testhooks.h)
for b in "$STAGE/ffd.exe" $([ $V113 = 1 ] && echo "$IN/ffd113.dll"); do
    grep -aq "this build has no test hooks (FFD_TEST_HOOKS=OFF)" "$b" || { echo "$(basename "$b") was built with the test hooks ON (FFD_TEST_HOOKS): not a release build" >&2; exit 1; }
done
grep -aq "FFDimensions sdl-devices.patch: only input devices start a search" "$IN/SDL3.dll" || { echo "SDL3.dll is built without tools/win/sdl-devices.patch" >&2; exit 1; }
tools/pack/check-marker.sh "$STAGE/ffd.exe" $([ $V113 = 1 ] && echo "$IN/ffd113.dll") || exit 1  # the pixel art download: on or off, as release/pack-source.txt says
tools/pack/check-version.sh "$STAGE/ffd.exe" $([ $V113 = 1 ] && echo "$IN/ffd113.dll") || exit 1  # both are the version this package is for
# The VC++ runtime, app-local (ORCH/owner 12-10, decision (a)): the prebuilt webgpu_dawn.dll and dxcompiler.dll import it; our own modules
# link the CRT statically. From the Build Tools' redist folder (never System32), the newest Microsoft.VC*.CRT, and it must be at least the
# toolset Dawn's DLLs were linked with (Microsoft's rule for the redistributable). FFD_VCRT_ALLOW_OLDER=1 = test packages only: the zip
# gets "-oldvcrt" in its name. Every runtime function Dawn's DLLs import must be exported by the copied DLLs either way.
VSDIR=${VSDIR:-"C:/Program Files (x86)/Microsoft Visual Studio/18/BuildTools"}
VCRT=$(ls -d "$(upath "$VSDIR")"/VC/Redist/MSVC/[0-9]*/x64/Microsoft.VC*.CRT 2>/dev/null | sort -V | tail -1)
[ -n "$VCRT" ] || { echo "no VC++ redist folder under $VSDIR/VC/Redist/MSVC" >&2; exit 1; }
VCRT_DLLS="msvcp140.dll vcruntime140.dll vcruntime140_1.dll msvcp140_atomic_wait.dll"
VCRT_OLD=0
python3 - "$VCRT" "$(wpath "$VCRT")" "$ROOT/out/webgpu_dawn.dll" "$ROOT/out/dxcompiler.dll" $VCRT_DLLS <<'PY' || VCRT_OLD=$?
import re, subprocess, sys
crt, crt_win, dawn, dxc, *dlls = sys.argv[1:]
def objdump(f): return subprocess.run(["objdump", "-p", f], capture_output=True, text=True, check=True).stdout
def imports(f):
    cur, res = None, {}
    for l in objdump(f).splitlines():
        m = re.match(r"\s*DLL Name: (\S+)", l)
        if m: cur = m.group(1).lower(); res.setdefault(cur, set()); continue
        m = re.match(r"\s+[0-9a-f]{8}\s+\S+\s+[0-9a-f]{4}\s+(\S+)$", l)
        if cur and m: res[cur].add(m.group(1))
        elif not l.strip(): cur = None
    return res
need = {}
for f in (dawn, dxc):
    for d, s in imports(f).items():
        if d.startswith(("msvcp140", "vcruntime140")): need.setdefault(d, set()).update(s)
extra = sorted(set(need) - set(dlls))
if extra: sys.exit("Dawn's DLLs also import %s: add them to VCRT_DLLS" % extra)
for d, s in need.items():
    miss = s - set(re.findall(r"\+base\[\s*\d+\]\s+[0-9a-f]{4}\s+(\S+)", objdump(f"{crt}/{d}")))
    if miss: sys.exit("%s in %s lacks %d functions Dawn imports, e.g. %s" % (d, crt, len(miss), sorted(miss)[:3]))
def linker(f):
    o = objdump(f)
    return tuple(int(re.search(r"M%sLinkerVersion\s+(\d+)" % k, o).group(1)) for k in ("ajor", "inor"))
built = max(linker(dawn), linker(dxc))
ps = "; ".join("(Get-Item -LiteralPath '%s\\%s').VersionInfo.FileVersion" % (crt_win, d) for d in dlls)
vers = subprocess.run(["powershell.exe", "-NoProfile", "-Command", ps], capture_output=True, text=True, check=True).stdout.split()
have = min(tuple(int(x) for x in v.split(".")[:2]) for v in vers)
print("VC++ runtime %s (%s), Dawn's DLLs linked with toolset %d.%d; all %d imported functions present"
      % (crt_win, ", ".join(vers), *built, sum(map(len, need.values()))))
if have < built:
    print("VC++ runtime %d.%d is older than the toolset %d.%d Dawn's DLLs were built with: update the Build Tools" % (*have, *built), file=sys.stderr)
    sys.exit(3)
PY
case $VCRT_OLD in
    0) ;;
    3) [ "${FFD_VCRT_ALLOW_OLDER:-0}" = 1 ] || exit 1
       echo "FFD_VCRT_ALLOW_OLDER=1: test package with the older runtime" >&2
       NEW="$NAME-oldvcrt"; mv "$STAGE" "$DIST/stage/$NEW"; NAME=$NEW; STAGE="$DIST/stage/$NAME"; IN="$STAGE/$PARTS"; rm -f "$DIST/$NAME.zip" ;;
    *) exit 1 ;;
esac
for d in $VCRT_DLLS; do cp "$VCRT/$d" "$IN/"; done
{ sed '/<\/assembly>/d' "$ROOT/out/$PARTS/$PARTS.manifest"; for d in $VCRT_DLLS; do echo "  <file name=\"$d\"/>"; done; echo '</assembly>'; } > "$IN/$PARTS.manifest"
cp -r "$ROOT/out/deps/fonts" "$IN/deps/"
for f in OFL.txt OFL-CJK.txt; do sed 's/$/\r/' "tools/fonts/$f" > "$IN/deps/fonts/$f"; done   # the fonts' licences ship with them (OFL)
sed 's/$/\r/' tools/win/README-dist.txt > "$STAGE/README.txt"        # CRLF for Notepad
{ echo "$PARTS"; (cd "$IN" && find . -type f | sed 's#^\./##' | LC_ALL=C sort); } > "$DIST/stage/files.txt" && mv "$DIST/stage/files.txt" "$IN/files.txt"  # the update clears an old version's folder by this list (update_win.c)
cp recomplauncher.json "$STAGE/recomplauncher.json"                    # RecompLauncher reads it from the top of the zip (docs/orch/RECOMPLAUNCHER-PLAN.md)
{ cat tools/win/THIRD-PARTY.txt
  if [ $V113 = 1 ]; then for t in tools/v113/THIRD-PARTY-v113.txt tools/v113/THIRD-PARTY-v113-x86_64.txt; do printf '\n'; cat "$t"; done; fi
} | sed 's/$/\r/' > "$STAGE/THIRD-PARTY.txt"
python3 - "$DIST/stage" "$NAME" "$DIST/$NAME.zip" <<'PY'
import os, sys, zipfile
stage, name, out = sys.argv[1:]
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    all_ = sorted(os.path.relpath(os.path.join(d, f), stage) for d, _, files in os.walk(os.path.join(stage, name)) for f in files)
    exe = os.path.join(name, "ffd.exe")
    # ffd.exe last: unpacked over an older version and cut off in the middle, the old program is still there with all its files (exFAT keeps this order)
    for f in [f for f in all_ if f != exe] + [exe]: z.write(os.path.join(stage, f), f)
PY
rm -rf "$DIST/stage"
# no game files: nothing from the APKs (lib, obb, raw resources, apks) and no saves
python3 - "$DIST/$NAME.zip" "$PARTS" <<'PY'
import sys, zipfile
parts = sys.argv[2]
names = zipfile.ZipFile(sys.argv[1]).namelist()
bad = [n for n in names if n.lower().endswith((".so", ".obb", ".apk", ".dat", ".bin", ".ogg", ".png"))
       or "/raw/" in n or "/game/" in n or "ffd-data" in n]
inside = {parts + ".manifest", "files.txt", "ffd113.dll", "SDL3.dll", "webgpu_dawn.dll", "dxcompiler.dll", "dxil.dll",
           "deps/fonts/OFL.txt", "deps/fonts/OFL-CJK.txt",
           "msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll", "msvcp140_atomic_wait.dll"}
allowed = {"ffd.exe", "README.txt", "THIRD-PARTY.txt", "recomplauncher.json"} | {parts + "/" + n for n in inside}
extra = [n for n in names if n.split("/", 1)[1] not in allowed and not n.split("/", 1)[1].startswith(parts + "/deps/fonts/Noto")]
for n in names: print("  " + n)
missing = [a for a in ["ffd.exe", "recomplauncher.json"] + sorted(parts + "/" + n for n in inside if n != "ffd113.dll") if not any(n.split("/", 1)[1] == a for n in names if "/" in n)]
if bad or extra or missing: sys.exit("unexpected files in the zip: %s, missing: %s" % (bad + extra, missing))
if names[-1].split("/", 1)[1] != "ffd.exe": sys.exit("ffd.exe isn't the last file in the zip but %s" % names[-1])
print("zip ok: %d files, no game files, ffd.exe last" % len(names))
PY
# no build-machine paths in our binaries (__FILE__, clang's lambda names; CMake -fmacro-prefix-map). Dawn's own CI paths (D:\a\dawn) are not ours.
python3 - "$DIST/$NAME.zip" "$WIN_ROOT" "$PWD" <<'PY'
import re, sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
roots = {sys.argv[2], sys.argv[2].replace("/", "\\"), sys.argv[3]}
pat = re.compile(b"|".join([re.escape(r.encode()) for r in roots] + [rb"/home/[^/]+/", rb"[A-Za-z]:\\Users\\"]), re.I)
hits = [(n, m.group().decode(errors="replace")) for n in z.namelist() if n.endswith(("/ffd.exe", "/ffd113.dll"))
        for m in [pat.search(z.read(n))] if m]
if hits: sys.exit("build-machine paths in the package: %s" % hits)
print("no build-machine paths in ffd.exe / ffd113.dll")
PY
# every file's RAW bytes (ASCII + UTF-16LE; strings skips sections such as DWARF or a PE's debug directory): no build-machine paths, user
# name or e-mail local part (tools/pathcheck.py; FFD_PATHCHECK_EXTRA adds words). Fails the build.
python3 tools/pathcheck.py "$DIST/$NAME.zip" || { echo "package has build-machine paths or personal names: not released" >&2; exit 1; }
ls -l "$DIST/$NAME.zip"
