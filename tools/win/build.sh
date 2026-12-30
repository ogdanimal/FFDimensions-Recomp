#!/usr/bin/env bash
# Windows x64 build driven from WSL (docs/PLATFORM-WINDOWS.md). The generator runs here (its C output is the same on
# every host); sources, generated C, dependencies and game files are copied to a Windows folder and compiled there by
# tools/win/build.bat (clang + MSVC libraries, CMake, Ninja).
# Usage: tools/win/build.sh [WINDOWS_ROOT]      default D:/ffd-build  (keep build output off C:)
#   <root>/src   sources + build/gen     <root>/deps  Dawn, SDL3, fonts     <root>/out   ffd.exe, ffd-headless.exe
#   <root>/game  libjniproxy.so, main.obb, raw/   (from orig/; never commit these)
# Also runs under Git Bash on a Windows host (GitHub Actions, .github/workflows/validate.yml): paths through cygpath instead of wslpath,
# copies with cp when rsync is missing, and these switches (all off locally):
#   FFD_PREBUILT_GEN=1  build/gen is already there (decrypted from the codegen job): the generator is not run (no orig/ in CI)
#   FFD_VERSION=x       the version for ffd.exe's resources instead of git describe (CI: the tag's version or the commit)
#   FFD_CI=1            no game files copied, no priority lowering, the icon comes prebuilt (build/win/ffd.ico from the codegen job)
set -euo pipefail
cd "$(dirname "$0")/../.."
if command -v wslpath > /dev/null 2>&1; then upath() { wslpath -u "$1"; }; wpath() { wslpath -w "$1"; }
else upath() { cygpath -u "$1"; }; wpath() { cygpath -w "$1"; }; fi
# rsync -a --delete SRC... DEST/ (DEST ends in /), or cp -a into a fresh DEST where rsync is missing (Git Bash)
sync_to() { if command -v rsync > /dev/null 2>&1; then rsync -a --delete "$@"; else local d=${*: -1}; mkdir -p "$d"; cp -a "${@:1:$#-1}" "$d"; fi; }
# our own sources: compared by content, a changed file gets the time of the copy. With -a (the source's time) a file edited while a build ran
# arrived later with a time older than its object, and Ninja kept the old object (12-22: an exe that mixed two commits)
sync_src() { if command -v rsync > /dev/null 2>&1; then rsync -rlpc --delete "$@"; else sync_to "$@"; fi; }
WIN_ROOT=${1:-D:/ffd-build}
ROOT=$(upath "$WIN_ROOT")
DAWN_VERSION=$(sed -n 's/^DAWN_VERSION=\([^ ]*\).*/\1/p' tools/fetch-deps.sh)
SDL_REF=$(sed -n 's/^SDL_REF=\([^ ]*\).*/\1/p' tools/fetch-deps.sh)

if [ "${FFD_PREBUILT_GEN:-0}" = 1 ]; then
    [ -f build/gen/funcs.h ] || { echo "FFD_PREBUILT_GEN=1 but no build/gen/funcs.h" >&2; exit 1; }
    tools/mkhashes.sh > /dev/null   # build/gen/import_hashes.h, from config/ only
else
    nice -n 10 make -j4 build/gen/funcs.h build/gen/import_hashes.h >/dev/null
fi
[ -d build/deps/fonts ] || tools/fetch-deps.sh fonts
mkdir -p "$ROOT/src/build" "$ROOT/deps" "$ROOT/game"
sync_src src tools release release-notes CMakeLists.txt "$ROOT/src/"  # (release-notes: "What's new in this version", tools/pack/news.cmake)
rm -rf "$ROOT/src/tools/difftest" "$ROOT/src/tools/ghidra"
sync_src build/gen "$ROOT/src/build/"
# the 1.1.3 engine (ffd113.dll, src/v113 added by the root CMakeLists when build/third_party/dynarmic exists): dynarmic + Boost headers
# from tools/v113/fetch-dynarmic.sh, where src/v113/CMakeLists.txt looks for them (<sources>/build/third_party)
if [ -f build/third_party/dynarmic/CMakeLists.txt ]; then
    sync_to build/third_party/dynarmic build/third_party/boost_1_86_0 "$ROOT/src/build/third_party/"
fi
# icon (placeholder from tools/mkicon.c, no game art) and version for ffd.exe's resources (tools/win/ffd.rc.in)
mkdir -p build/win
if [ "${FFD_CI:-0}" = 1 ]; then [ -s build/win/ffd.ico ] || { echo "FFD_CI=1 needs the prebuilt build/win/ffd.ico" >&2; exit 1; }
elif [ ! -s build/win/ffd.ico ] || [ tools/mkicon.c -nt build/win/ffd.ico ]; then
    cc -O2 -o build/win/mkicon tools/mkicon.c -lm
    build/win/mkicon build/deps/fonts/NotoSans-Regular.ttf build/win/icon1024.png
    convert build/win/icon1024.png -define icon:auto-resize=256,128,64,48,32,16 build/win/ffd.ico
fi
v=${FFD_VERSION:-$(git describe --tags --always --dirty 2>/dev/null || echo dev)}
[ "$(cat build/win/version.txt 2>/dev/null)" = "$v" ] || echo "$v" > build/win/version.txt
mkdir -p "$ROOT/src/build/win" && cp build/win/ffd.ico build/win/version.txt "$ROOT/src/build/win/"
cp -a build/deps/fonts "$ROOT/deps/"
# the game files for local test runs only (never in CI, never in a package: tools/win/package.sh checks)
if [ "${FFD_CI:-0}" != 1 ]; then rsync -a orig/lib/arm64-v8a/libjniproxy.so orig/assets/main.obb orig/raw "$ROOT/game/"; fi

if [ ! -f "$ROOT/deps/dawn/lib/webgpu_dawn.lib" ]; then
    echo "== Dawn $DAWN_VERSION (dawn-windows-amd64)"
    rm -rf "$ROOT/deps/dawn" "$ROOT/deps/dawn.tmp" && mkdir -p "$ROOT/deps/dawn.tmp"
    curl -fL --retry 3 -o "$ROOT/deps/dawn.tar.gz" \
        "https://github.com/encounter/dawn/releases/download/$DAWN_VERSION/dawn-windows-amd64.tar.gz"
    tools/verify-download.sh "$ROOT/deps/dawn.tar.gz" "dawn-$DAWN_VERSION/dawn-windows-amd64.tar.gz"
    tar -xzf "$ROOT/deps/dawn.tar.gz" -C "$ROOT/deps/dawn.tmp"
    mv "$ROOT/deps/dawn.tmp" "$ROOT/deps/dawn" && rm "$ROOT/deps/dawn.tar.gz"
fi
if [ ! -f "$ROOT/deps/sdl-src/CMakeLists.txt" ]; then
    echo "== SDL3 $SDL_REF source"
    rm -rf "$ROOT/deps/sdl-src" && mkdir -p "$ROOT/deps/sdl-src"
    curl -fL --retry 3 -o "$ROOT/deps/sdl.tar.gz" "https://github.com/libsdl-org/SDL/archive/refs/tags/$SDL_REF.tar.gz"
    tools/verify-download.sh "$ROOT/deps/sdl.tar.gz" "sdl-$SDL_REF.tar.gz"
    tar -xzf "$ROOT/deps/sdl.tar.gz" -C "$ROOT/deps/sdl-src" --strip-components=1 && rm "$ROOT/deps/sdl.tar.gz"
fi

# our one change to SDL, Windows only (what it does: the patch). Another patch than the one that is in: the sources anew first; then SDL3.dll is built again
P=$PWD/tools/win/sdl-devices.patch; ps=$(sha256sum < "$P" | cut -c1-16)
if [ "$(cat "$ROOT/deps/sdl-src/ffd-patch.txt" 2>/dev/null)" != "$ps" ]; then
    [ ! -f "$ROOT/deps/sdl-src/ffd-patch.txt" ] || { echo "tools/win/sdl-devices.patch has changed: remove $ROOT/deps/sdl-src, then build again" >&2; exit 1; }
    # (git, not patch: it is surely there; the ceiling: also when the folder lies inside somebody's repository)
    ( cd "$ROOT/deps/sdl-src" && GIT_CEILING_DIRECTORIES=$(dirname "$PWD") git -c core.autocrlf=false apply -p1 "$P" ) || exit 1
    grep -q "FFDimensions sdl-devices.patch" "$ROOT/deps/sdl-src/src/hidapi/SDL_hidapi.c" || { echo "tools/win/sdl-devices.patch did not take" >&2; exit 1; }
    rm -f "$ROOT/deps/sdl3-dll/cmake/SDL3Config.cmake"   # (build.bat builds SDL when this file is missing)
    echo "$ps" > "$ROOT/deps/sdl-src/ffd-patch.txt"
fi

W=$(wpath "$ROOT")
cd "$ROOT"   # cmd.exe needs a Windows working directory
# Light on the owner's PC: build.bat caps Ninja at FFD_JOBS (default 4) jobs, and cmd.exe runs at BelowNormal priority
# (its compilers inherit that class). Set before vcvars64 finishes, so before any compiler starts.
export FFD_JOBS=${FFD_JOBS:-4}; export FFD_DEBUGINFO=${FFD_DEBUGINFO:-0}; export FFD_TEST_HOOKS=${FFD_TEST_HOOKS:-ON}  # OFF from package.sh (Fable 6.3)
export WSLENV="${WSLENV:+$WSLENV:}FFD_JOBS:FFD_DEBUGINFO:FFD_TEST_HOOKS${FFD_MSVC_VER:+:FFD_MSVC_VER}"
if [ "${FFD_CI:-0}" = 1 ]; then  # Git Bash: no argument path conversion for cmd's /d /c; full speed, no priority loop
    MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL='*' cmd.exe /d /c "$W\\src\\tools\\win\\build.bat" "$W\\src" "$W\\deps" "$W\\out"
    echo "built $W\\out\\ffd.exe and ffd-headless.exe (and ffd113.dll when the engine is in)"
    exit 0
fi
if [ -n "${FFD_QUIET_RUN:-}" ]; then  # the path of quiet-run.exe (tools/win/quiet-run.sh): no console window on the owner's screen, BelowNormal from the start
    "$FFD_QUIET_RUN" -limit 3600 cmd.exe /d /c "$W\\src\\tools\\win\\build.bat" "$W\\src" "$W\\deps" "$W\\out" || exit 1
    echo "built $W\\out\\ffd.exe and ffd-headless.exe (and ffd113.dll when the engine is in)"
    exit 0
fi
cmd.exe /d /c "$W\\src\\tools\\win\\build.bat" "$W\\src" "$W\\deps" "$W\\out" &
bp=$!
for _ in 1 2 3 4 5 6 7 8 9 10; do
    powershell.exe -NoProfile -Command "\$n=0; Get-CimInstance Win32_Process -Filter \"Name='cmd.exe'\" | Where-Object { \$_.CommandLine -like '*build.bat*' } | ForEach-Object { (Get-Process -Id \$_.ProcessId).PriorityClass='BelowNormal'; \$n++ }; if (\$n -eq 0) { exit 1 }" >/dev/null 2>&1 && break
    sleep 0.3
done
wait $bp
echo "built $W\\out\\ffd.exe and ffd-headless.exe (and ffd113.dll when the engine is in)"
