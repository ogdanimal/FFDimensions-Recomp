#!/usr/bin/env bash
# host-checks.sh PKGDIR [ARCHIVE]: CI checks of a desktop package WITHOUT game data (BACKLOG #12 option A, docs/orch/CI-SMOKE-PLAN.md).
# Runs the packaged ffd / ffd.exe (release build: no test hooks) on an empty data folder and on dummy files we make here, never on a
# game file. Checks:
#   1. boot without the game: exit 1, "1.2.0 not imported" + the first-run text (FFD_NO_DIALOGS: the text goes to stderr, the folder
#      picker answers "cancelled"; no display needed)
#   2-4. --rl-import (RecompLauncher's prepare step): no folder / an empty folder / three dummy files named like the Google Play files:
#      exit 1 and the one-line "wrong-input game ..." the launcher shows
#   5. the package's recomplauncher.json is the repository's (the launcher-json job checks that one against the schema)
#   6. unit tests (Linux only: pure C, the same on every platform): tools/win/obbfile-test.c, artkeep-test.c, winfit-test.c, ratelist-test.c, remap-test.c, tools/win/remap-places-test.c, padstate-test.c, fourjob-test.c, savelimit-test.c, rando-test.c, overlay-test.c, runfile-test.c, runcount-test.c, textsafe-test.c, savecheck-test.c, titleword-test.c, tilehole-test.c, mapsave-test.c, sheetahead-test.c,
#      tools/ci/hidewin-check.sh (no window past the guard of hidden runs),
#      tools/ci/dl-rules.c (the download's rules), curl's numbers, tools/pack/test-pack-source.sh (wrong address files stop the build)
#   7. ARCHIVE given: refuse-game + pathcheck on it (as release.yml does on the draft)
# Exit 0 = all PASS. Prints one line per check; nothing is uploaded.
set -u
PKG=${1:?usage: host-checks.sh PKGDIR [ARCHIVE]}; ARC=${2:-}
R=$(cd "$(dirname "$0")/../.." && pwd)
EXE="$PKG/ffd"; [ -f "$PKG/ffd.exe" ] && EXE="$PKG/ffd.exe"
[ -f "$EXE" ] || { echo "FAIL no ffd / ffd.exe in $PKG"; exit 1; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
# ffd.exe gets Windows paths: Git Bash on the runner (cygpath), or WSL for a local run (wslpath; TMPDIR on a Windows drive)
W() { if [ "$EXE" = "$PKG/ffd" ]; then echo "$1"; elif command -v cygpath > /dev/null; then cygpath -m "$1"; else wslpath -m "$1"; fi; }
# From WSL a variable reaches ffd.exe only when WSLENV names it. Without that the checks would run in the real data folder of whoever is signed in: name them
# here, and look with a harmless Windows program whether they arrive, before the first start
if [ "$EXE" != "$PKG/ffd" ] && ! command -v cygpath > /dev/null; then
    export WSLENV="FFD_DATA_DIR:FFD_NO_DIALOGS:FFD_HIDDEN_WINDOW${WSLENV:+:$WSLENV}"
    [ "$(cd /mnt/c && FFD_DATA_DIR=X:/checks FFD_HIDDEN_WINDOW=1 cmd.exe /d /c 'echo %FFD_DATA_DIR%%FFD_HIDDEN_WINDOW%' 2> /dev/null | tr -d '\r')" = "X:/checks1" ] || { echo "FAIL the test data folder does not reach Windows programs: nothing started"; exit 1; }
fi
NP=0; NF=0
ok() { echo "PASS $1"; NP=$((NP + 1)); }
no() { echo "FAIL $1: $2"; NF=$((NF + 1)); }
# run NAME ARGS...: a fresh data folder, no dialogs; $T/NAME.out / .err, $RC
run() {
    local n=$1; shift
    mkdir -p "$T/d-$n"
    # a Linux runner has no display: SDL's dummy video driver lets SDL_Init pass (the checks never draw)
    local vd=${SDL_VIDEO_DRIVER:-}; [ "$EXE" = "$PKG/ffd" ] && [ -z "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ] && [ -z "$vd" ] && vd=dummy
    env ${vd:+SDL_VIDEO_DRIVER=$vd} FFD_DATA_DIR="$(W "$T/d-$n")" FFD_NO_DIALOGS=1 FFD_HIDDEN_WINDOW=1 timeout 120 "$EXE" "$@" > "$T/$n.out" 2> "$T/$n.err"; RC=$?
    tr -d '\r' < "$T/$n.out" > "$T/$n.o"; tr -d '\r' < "$T/$n.err" > "$T/$n.e"
}
has() { grep -qF -- "$2" "$T/$1"; }

run boot
if [ $RC = 1 ] && has boot.e "1.2.0 not imported" && has boot.e "It does not include the game"; then ok "boot without the game (exit 1, first-run text)"
else no "boot without the game" "exit $RC; $(head -c 300 "$T/boot.e" | tr '\n' ' ')"; fi

FILES="base.apk, split_asset_pack.apk, split_config.arm64_v8a.apk"
run rl-none --rl-import
if [ $RC = 1 ] && has rl-none.o "wrong-input game No folder was given."; then ok "--rl-import without a folder"
else no "--rl-import without a folder" "exit $RC; $(head -c 300 "$T/rl-none.o")"; fi

mkdir -p "$T/empty"
run rl-empty --rl-import "$(W "$T/empty")"
if [ $RC = 1 ] && has rl-empty.o "wrong-input game Missing from this folder: $FILES (Google Play version 1.2.0)."; then ok "--rl-import on an empty folder"
else no "--rl-import on an empty folder" "exit $RC; $(head -c 300 "$T/rl-empty.o")"; fi

mkdir -p "$T/dummy"
for f in base.apk split_config.arm64_v8a.apk split_asset_pack.apk; do echo "not a game file (CI dummy)" > "$T/dummy/$f"; done
run rl-dummy --rl-import "$(W "$T/dummy")"
if [ $RC = 1 ] && has rl-dummy.o "wrong-input game Not the Google Play version 1.2.0 file: $FILES."; then ok "--rl-import on dummy files"
else no "--rl-import on dummy files" "exit $RC; $(head -c 300 "$T/rl-dummy.o")"; fi

if cmp -s "$PKG/recomplauncher.json" "$R/recomplauncher.json"; then ok "recomplauncher.json = the repository's"
else no "recomplauncher.json" "missing or not the repository's"; fi

if [ "$EXE" = "$PKG/ffd" ]; then
    CC=${CC:-cc}
    for t in obbfile-test artkeep-test winfit-test padstate-test fourjob-test savelimit-test rando-test overlay-test runfile-test runcount-test textsafe-test savecheck-test titleword-test tilehole-test ratelist-test mapsave-test sheetahead-test mapdata-test bstdata-test bstseen-test mapplace-test mapseen-test mapview-test twofinger-test; do
        if "$CC" -O1 -Wall -Werror -o "$T/$t" "$R/tools/win/$t.c" -lm && "$T/$t" > "$T/$t.txt"; then ok "unit $t ($(grep -c '^PASS ' "$T/$t.txt") cases)"
        else no "unit $t" "$(grep FAIL "$T/$t.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    done
    # remap.c's own test: SDL's headers (key and button numbers) from the build's dependencies, no SDL library
    if "$CC" -O1 -Wall -Werror -Wno-enum-compare -I"$R/build/deps/sdl-src/include" -I"$R/build/gen" -I"$R/src/runtime" -o "$T/remap-test" "$R/tools/win/remap-test.c" && "$T/remap-test" > "$T/remap-test.txt"
    then ok "unit remap-test ($(grep -c '^PASS ' "$T/remap-test.txt") cases)"
    else no "unit remap-test" "$(grep FAIL "$T/remap-test.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    if python3 "$R/tools/ci/pathcheck-test.py" > "$T/pathcheck-test.txt" 2>&1
    then ok "pathcheck-test ($(grep -c '^PASS ' "$T/pathcheck-test.txt") cases)"
    else no "pathcheck-test" "$(grep -v '^PASS' "$T/pathcheck-test.txt" | head -3 | tr '\n' ' ')"; fi
    if "$CC" -D_GNU_SOURCE -O1 -Wall -Werror -Wno-enum-compare -I"$R/build/deps/sdl-src/include" -I"$R/build/gen" -I"$R/src/runtime" -o "$T/remap-places" "$R/tools/win/remap-places-test.c" "$R/src/host/remap.c" && "$T/remap-places" > "$T/remap-places.txt"
    then ok "unit remap-places ($(grep -c '^PASS ' "$T/remap-places.txt") cases)"
    else no "unit remap-places" "$(grep FAIL "$T/remap-places.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    # a release must not go out with limited saving locked (fourjob.c): then every such code would "need a newer version". GitHub's build of a tag, or FFD_RELEASE=1
    if [ "${GITHUB_REF_TYPE:-}" = tag ] || [ -n "${FFD_RELEASE:-}" ]; then
        if grep -q '^#define FJ_LIMITS_BUILT 1' "$R/src/runtime/fourjob.c"; then ok "limited saving is unlocked"; else no "limited saving is still locked" "FJ_LIMITS_BUILT in src/runtime/fourjob.c"; fi
    fi
    # the pixel art download's rules against a made-up network (no socket), with the test hooks' 127.0.0.1 off, as in a release
    mkdir -p "$T/cfg"; echo '#define FFD_TEST_HOOKS 0' > "$T/cfg/ffd_testhooks.h"; { echo '#define FFD_PACK_ON 1'; echo '#define FFD_PACK_SIZE 0'; } > "$T/cfg/ffd_packsrc.h"
    if "$CC" -std=gnu11 -O1 -Wall -o "$T/dl-rules" -I"$T/cfg" -I"$R/src/runtime" "$R/tools/ci/dl-rules.c" "$R/src/host/packdl.c" "$R/src/runtime/sha256.c" && "$T/dl-rules" > "$T/dl.txt"; then ok "unit dl-rules ($(tail -n 1 "$T/dl.txt"))"
    else no "unit dl-rules" "$(grep FAILED "$T/dl.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    if echo '#include <curl/curl.h>' | "$CC" -E - > /dev/null 2>&1; then
        if "$CC" -w -fsyntax-only "$R/tools/ci/curl-opts.c"; then ok "curl's numbers"; else no "curl's numbers" "src/host/net_curl_opts.h differs from curl's own header"; fi
    else echo "SKIP curl's numbers (no curl/curl.h here: libcurl4-openssl-dev)"; fi
    # every row that asks has its question in v2_question, for both looks: no look has words of its own
    if grep -nE 'g_v2_cf == R_' "$R"/src/host/settings_*.inc "$R/src/host/settings_ui.c" > "$T/cf.txt"; then no "a question outside v2_question" "$(head -3 "$T/cf.txt" | tr '\n' ' ')"; else ok "the settings' questions stand in one place"; fi
    if bash "$R/tools/ci/hidewin-check.sh" > "$T/hw.txt" 2>&1; then ok "hidden test runs: $(sed -n 's/^PASS //p' "$T/hw.txt")"; else no "hidden test runs" "$(head -3 "$T/hw.txt" | tr '\n' ' ')"; fi
    if bash "$R/tools/pack/test-pack-source.sh" > "$T/ps.txt" 2>&1; then ok "pack-source.txt ($(tail -n 1 "$T/ps.txt"))"; else no "pack-source.txt" "$(grep FAILED "$T/ps.txt" | head -3 | tr '\n' ' ')"; fi
fi

if [ -n "$ARC" ]; then
    if python3 "$R/tools/ci/refuse-game.py" "$ARC" > "$T/rg.txt" 2>&1; then ok "refuse-game: $(tail -n 1 "$T/rg.txt")"; else no refuse-game "$(tail -n 3 "$T/rg.txt" | tr '\n' ' ')"; fi
    if python3 "$R/tools/pathcheck.py" "$ARC" > "$T/pc.txt" 2>&1; then ok "pathcheck"; else no pathcheck "$(tail -n 3 "$T/pc.txt" | tr '\n' ' ')"; fi
fi

echo "host-checks: $NP passed, $NF failed"
[ $NF = 0 ]
