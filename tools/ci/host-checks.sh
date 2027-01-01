#!/usr/bin/env bash
# host-checks.sh PKGDIR [ARCHIVE]: CI checks of a desktop package WITHOUT game data (BACKLOG #12 option A, docs/orch/CI-SMOKE-PLAN.md).
# Runs the packaged ffd / ffd.exe (release build: no test hooks) on an empty data folder and on dummy files we make here, never on a
# game file. Checks:
#   1. boot without the game: exit 1, "1.2.0 not imported" + the first-run text (FFD_NO_DIALOGS: the text goes to stderr, the folder
#      picker answers "cancelled"; no display needed)
#   2-4. --rl-import (RecompLauncher's prepare step): no folder / an empty folder / three dummy files named like the Google Play files:
#      exit 1 and the one-line "wrong-input game ..." the launcher shows
#   5. the package's recomplauncher.json is the repository's (the launcher-json job checks that one against the schema)
#   5b. "What's new in this version": the lines of release-notes/v<version>.short.txt are in the program
#   6. unit tests (Linux only: pure C, the same on every platform): tools/win/obbfile-test.c, jobpoints-test.c, jobgifts-test.c, jobwork-test.c (both versions' layouts), artkeep-test.c, dirty-test.c, newstext-test.c, winfit-test.c, ratelist-test.c, remap-test.c, tools/win/remap-places-test.c, padstate-test.c, fourjob-test.c, savelimit-test.c, rando-test.c, overlay-test.c, runfile-test.c, runcount-test.c, textsafe-test.c, savecheck-test.c, titleword-test.c, tilehole-test.c, mapsave-test.c, sheetahead-test.c,
#      tools/ci/hidewin-check.sh (no window past the guard of hidden runs),
#      tools/ci/dl-rules.c (the download's rules), curl's numbers, tools/pack/test-pack-source.sh (wrong address files stop the build)
#   7. ARCHIVE given: refuse-game + pathcheck on it (as release.yml does on the draft)
# Exit 0 = no FAIL. Prints one line per check; nothing is uploaded. SKIP + reason = it did not run here: counted by itself, never a pass.
# macOS (by hand, no workflow starts it there): PKGDIR = the unpacked package, or an app of `make app` (then the package's own files are skipped). The same checks
# with the same strictness; clang warns about two things GCC doesn't: those warnings are off there for the tests that need it. The update's: tools/mac/updmac-test.py
set -u
PKG=${1:?usage: host-checks.sh PKGDIR [ARCHIVE]}; ARC=${2:-}
R=$(cd "$(dirname "$0")/../.." && pwd)
MAC=; [ "$(uname)" = Darwin ] && MAC=1
TOP=$PKG  # the package's top folder; empty = only an app was given
if [ -n "$MAC" ]; then case ${PKG%/} in
    *.app) PKG=${PKG%/}/Contents/MacOS TOP=;;
    *.app/Contents/MacOS) TOP=;;
    *) [ -d "$PKG/FFDimensions.app" ] && PKG=$PKG/FFDimensions.app/Contents/MacOS;; esac; fi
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
NP=0; NF=0; NS=0
ok() { echo "PASS $1"; NP=$((NP + 1)); }
no() { echo "FAIL $1: $2"; NF=$((NF + 1)); }
skip() { echo "SKIP $1: $2"; NS=$((NS + 1)); }
LIMIT=(timeout 120); command -v timeout > /dev/null || LIMIT=(perl -e 'alarm shift; exec @ARGV or exit 127' 120)  # (macOS has no timeout)
# run NAME ARGS...: a fresh data folder, no dialogs; $T/NAME.out / .err, $RC
run() {
    local n=$1; shift
    mkdir -p "$T/d-$n"
    # a Linux runner has no display: SDL's dummy video driver lets SDL_Init pass (the checks never draw)
    local vd=${SDL_VIDEO_DRIVER:-}; [ "$EXE" = "$PKG/ffd" ] && [ -z "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ] && [ -z "$vd" ] && vd=dummy
    env ${vd:+SDL_VIDEO_DRIVER=$vd} FFD_DATA_DIR="$(W "$T/d-$n")" FFD_NO_DIALOGS=1 FFD_HIDDEN_WINDOW=1 "${LIMIT[@]}" "$EXE" "$@" > "$T/$n.out" 2> "$T/$n.err"; RC=$?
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

# the update's own question to a new version (update_boot): its number and all its files. 77 = yes
if [ "$EXE" = "$PKG/ffd" ]; then
    v=$("$R/tools/pack/check-version.sh" "$EXE"); v=${v#* }; run upd-yes --update-check "$v"; y=$RC; run upd-no --update-check 0.0.1
    if [ $y = 77 ] && [ $RC = 1 ]; then ok "--update-check: version $v says yes, and only to its own number"; else no "--update-check" "exit $y for $v, $RC for another"; fi
fi

# a launcher's start and its setup step leave an unfinished update alone, and say what they say without one (update_boot in src/host/update.c)
if [ -n "$MAC" ]; then  # the Mac's update has other names and steps, and a test of its own with a stand-in for the game (a launcher's start is in it): no window, no network, only its own folder
    if [ "$(uname -m)" != arm64 ]; then skip "the update on macOS" "its stand-in is built for Apple silicon only"
    elif [ ! -f "$R/build/deps/sdl-src/include/SDL3/SDL.h" ]; then skip "the update on macOS" "no SDL headers here (build/deps, made by a build)"
    elif python3 "$R/tools/mac/updmac-test.py" "$T/updmac" "$R/build/deps/sdl-src/include" > "$T/um.txt" 2>&1; then ok "the update on macOS, a launcher's start too ($(tail -n 1 "$T/um.txt"))"
    else no "the update on macOS" "$(grep FAIL "$T/um.txt" | head -3 | tr '\n' ' ')$(tail -n 1 "$T/um.txt")"; fi
    rm -rf "$T/updmac"
elif [ "$EXE" = "$PKG/ffd" ]; then
    v=$("$R/tools/pack/check-version.sh" "$EXE"); v=${v#* }; mkdir -p "$T/l"; cp -a "$PKG" "$T/l/game"; cp -a "$PKG" "$T/l/game.update"
    w=0123456789abcdef0123456789abcdef; echo "$w new" > "$T/l/game/.ffd-update"; echo "$w old" > "$T/l/game.update/.ffd-update"  # (as the update itself binds them, update_linux.c)
    printf 'step=2\nstarts=1\nclosed=0\nswaps=1\nfrom=0.0.1\nto=%s\nword=%s\nend\n' "$v" $w > "$T/l/note"; cp "$T/l/note" "$T/l/game.update.txt"; keep=$EXE; EXE=$T/l/game/ffd PKG_=$PKG PKG=$T/l/game b=
    left() { cmp -s "$T/l/note" "$T/l/game.update.txt" && [ -x "$T/l/game.update/ffd" ] || b="$b the update was touched ($1);"; }
    run rl-note --rl-import; [ $RC = 1 ] && cmp -s "$T/rl-note.o" "$T/rl-none.o" || b="$b --rl-import: exit $RC, $(head -c 200 "$T/rl-note.o" | tr '\n' ' ');"; left "setup step"
    export RECOMPLAUNCHER=1; run rl-start; unset RECOMPLAUNCHER; [ $RC = 1 ] && cmp -s "$T/rl-start.o" "$T/boot.o" || b="$b a launcher's start: exit $RC, $(head -c 200 "$T/rl-start.o" | tr '\n' ' ');"; left "a launcher's start"
    # and the check itself: a direct start does see this note (here one that was cut off while unpacking: the folder goes)
    echo "$w old" > "$T/l/game/.ffd-update"; echo "$w new" > "$T/l/game.update/.ffd-update"; sed -i 's/^step=2/step=1/; s/^swaps=1/swaps=0/' "$T/l/game.update.txt"; run rl-direct; [ ! -e "$T/l/game.update" ] && [ ! -e "$T/l/game.update.txt" ] || b="$b a direct start did not clear up: this check proves nothing;"
    EXE=$keep PKG=$PKG_; if [ -z "$b" ]; then ok "a launcher's start leaves an unfinished update alone"; else no "a launcher and an unfinished update" "$b"; fi
fi

if [ -z "$TOP" ]; then skip "recomplauncher.json" "only an app was given; the file lies beside it in the package"
elif cmp -s "$TOP/recomplauncher.json" "$R/recomplauncher.json"; then ok "recomplauncher.json = the repository's"
else no "recomplauncher.json" "missing or not the repository's"; fi

# "What's new in this version" (src/host/newspage.c): the notes are built into each program with our code in it. Without their file a test build just has no such row and
# says nothing, so look here: every line of release-notes/v<version>.short.txt must stand in the program
n=$(sed -nE 's/^ *set\(FFD_RELEASE_VERSION "([0-9.]+)"\).*/\1/p' "$R/CMakeLists.txt" | head -1); s=$R/release-notes/v$n.short.txt
if [ -z "$n" ]; then no "What's new" "no version number in CMakeLists.txt"
elif [ ! -f "$s" ]; then skip "What's new" "no release-notes/v$n.short.txt yet"
else
    b=; k=0; for f in "$EXE" "$PKG/libffd113.so" "$PKG/ffd-$n/ffd113.dll"; do
        [ -f "$f" ] || continue
        k=$((k + 1)); while IFS= read -r l || [ -n "$l" ]; do l=${l%$'\r'}; [ -z "$l" ] || LC_ALL=C grep -aqF -- "$l" "$f" || { b="$b $(basename "$f"): \"$l\";"; break; }; done < "$s"
    done
    if [ -z "$b" ]; then ok "What's new: the notes of $n are in the program ($k files, $(grep -c . "$s") lines)"; else no "What's new: the notes of $n" "not in$b was release-notes there when it was built?"; fi
fi

if [ "$EXE" = "$PKG/ffd" ]; then
    CC=${CC:-cc}
    # clang's own warnings, off only there: a table whose range is filled and one entry set again (remap.c: meant so), and a struct handed over before it is filled (artkeep-test.c)
    WI= WU=; if [ -n "$MAC" ]; then WI=-Wno-initializer-overrides WU="-Wno-unknown-warning-option -Wno-uninitialized-const-pointer"; fi
    for t in dirty-test newstext-test obbfile-test artkeep-test oggkeep-test winfit-test padstate-test fourjob-test savelimit-test rando-test overlay-test runfile-test runcount-test textsafe-test savecheck-test titleword-test tilehole-test ratelist-test lootrate-test rewardrate-test mapsave-test sheetahead-test mapdata-test bstdata-test bstseen-test bstcount-test bstold-test mapplace-test mapseen-test mapview-test twofinger-test entrance-test jobpoints-test jobgifts-test jobwork-test; do
        w=; [ $t = artkeep-test ] && w=$WU
        if "$CC" -O1 -Wall -Werror $w -o "$T/$t" "$R/tools/win/$t.c" -lm && "$T/$t" > "$T/$t.txt"; then ok "unit $t ($(grep -c '^PASS ' "$T/$t.txt") cases)"
        else no "unit $t" "$(grep FAIL "$T/$t.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    done
    if "$CC" -DFFD_V113 -O1 -Wall -Werror -o "$T/jobwork113" "$R/tools/win/jobwork-test.c" && "$T/jobwork113" > "$T/jobwork113.txt"; then ok "unit jobwork-test, 1.1.3 ($(grep -c '^PASS ' "$T/jobwork113.txt") cases)"
    else no "unit jobwork-test, 1.1.3" "$(grep FAIL "$T/jobwork113.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    # remap.c's own test: SDL's headers (key and button numbers) from the build's dependencies, no SDL library
    if "$CC" -O1 -Wall -Werror -Wno-enum-compare $WI -I"$R/build/deps/sdl-src/include" -I"$R/build/gen" -I"$R/src/runtime" -o "$T/remap-test" "$R/tools/win/remap-test.c" && "$T/remap-test" > "$T/remap-test.txt"
    then ok "unit remap-test ($(grep -c '^PASS ' "$T/remap-test.txt") cases)"
    else no "unit remap-test" "$(grep FAIL "$T/remap-test.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    # the update's pages (updpages.c): SDL's headers only, the core and the painter are made up in the test
    if "$CC" -O1 -Wall -Werror -Wno-enum-compare -I"$R/build/deps/sdl-src/include" -I"$R/build/gen" -I"$R/src/runtime" -o "$T/updpages-test" "$R/tools/win/updpages-test.c" -lm && "$T/updpages-test" > "$T/updpages-test.txt"
    then ok "unit updpages-test ($(grep -c '^PASS ' "$T/updpages-test.txt") cases)"
    else no "unit updpages-test" "$(grep FAIL "$T/updpages-test.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    # a window over a page (menukit.c): the page below is not sent again, and the screen is as it was
    if "$CC" -O1 -Wall -Wno-enum-compare -Wno-unused-function -I"$R/build/deps/sdl-src/include" -I"$R/build/gen" -I"$R/src/runtime" -o "$T/pageover-test" "$R/tools/win/pageover-test.c" "$R/src/host/menukit.c" -lm && "$T/pageover-test" > "$T/pageover-test.txt"
    then ok "unit pageover-test ($(grep -c '^PASS ' "$T/pageover-test.txt") cases)"
    else no "unit pageover-test" "$(grep FAIL "$T/pageover-test.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    # the pages' painter (bluepage.c): a click counts where the words stand, whatever was drawn since
    if "$CC" -O1 -Wall -Werror -Wno-enum-compare -I"$R/build/deps/sdl-src/include" -I"$R/build/gen" -I"$R/src/runtime" -o "$T/bluepage-test" "$R/tools/win/bluepage-test.c" -lm && "$T/bluepage-test" > "$T/bluepage-test.txt"
    then ok "unit bluepage-test ($(grep -c '^PASS ' "$T/bluepage-test.txt") cases)"
    else no "unit bluepage-test" "$(grep FAIL "$T/bluepage-test.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    if python3 "$R/tools/ci/pathcheck-test.py" > "$T/pathcheck-test.txt" 2>&1
    then ok "pathcheck-test ($(grep -c '^PASS ' "$T/pathcheck-test.txt") cases)"
    else no "pathcheck-test" "$(grep -v '^PASS' "$T/pathcheck-test.txt" | head -3 | tr '\n' ' ')"; fi
    if "$CC" -D_GNU_SOURCE -O1 -Wall -Werror -Wno-enum-compare $WI -I"$R/build/deps/sdl-src/include" -I"$R/build/gen" -I"$R/src/runtime" -o "$T/remap-places" "$R/tools/win/remap-places-test.c" "$R/src/host/remap.c" && "$T/remap-places" > "$T/remap-places.txt"
    then ok "unit remap-places ($(grep -c '^PASS ' "$T/remap-places.txt") cases)"
    else no "unit remap-places" "$(grep FAIL "$T/remap-places.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    # a release must not go out with limited saving locked (fourjob.c): then every such code would "need a newer version". GitHub's build of a tag, or FFD_RELEASE=1
    if [ "${GITHUB_REF_TYPE:-}" = tag ] || [ -n "${FFD_RELEASE:-}" ]; then
        if grep -q '^#define FJ_LIMITS_BUILT 1' "$R/src/runtime/fourjob.c"; then ok "limited saving is unlocked"; else no "limited saving is still locked" "FJ_LIMITS_BUILT in src/runtime/fourjob.c"; fi
    fi
    # the pixel art download's rules against a made-up network (no socket), with the test hooks' 127.0.0.1 off, as in a release
    mkdir -p "$T/cfg"; echo '#define FFD_TEST_HOOKS 0' > "$T/cfg/ffd_testhooks.h"; { echo '#define FFD_PACK_ON 1'; echo '#define FFD_PACK_SIZE 0'; } > "$T/cfg/ffd_packsrc.h"
    if "$CC" -std=gnu11 -O1 -Wall -o "$T/dl-rules" -I"$T/cfg" -I"$R/src/runtime" "$R/tools/ci/dl-rules.c" "$R/src/host/packdl.c" "$R/src/host/net_get.c" "$R/src/runtime/sha256.c" && "$T/dl-rules" > "$T/dl.txt"; then ok "unit dl-rules ($(tail -n 1 "$T/dl.txt"))"
    else no "unit dl-rules" "$(grep FAILED "$T/dl.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    if "$CC" -std=gnu11 -O1 -Wall -o "$T/net-get" -I"$T/cfg" -I"$R/src/runtime" "$R/tools/ci/net-get-test.c" "$R/src/host/net_get.c" "$R/src/runtime/sha256.c" && "$T/net-get" > "$T/nget.txt"; then ok "unit net-get ($(tail -n 1 "$T/nget.txt"))"
    else no "unit net-get" "$(grep FAILED "$T/nget.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    # a test build may ask a server on this computer, and never by way of a proxy
    if [ -n "$MAC" ]; then skip "unit net-local" "it tests net_curl.c, which is the Linux one; no test runs net_mac.m's rule"
    elif mkdir -p "$T/hkl" && { echo '#define FFD_TEST_HOOKS 1' > "$T/hkl/ffd_testhooks.h"; printf '#define FFD_PACK_ON 1\n#define FFD_PACK_SIZE 0\n' > "$T/hkl/ffd_packsrc.h"; } &&
        "$CC" -std=gnu11 -O1 -Wall -I"$T/hkl" -I"$R/src/runtime" -o "$T/net-local" "$R/tools/ci/net-local-test.c" "$R/src/host/net_curl.c" -ldl -lpthread && "$T/net-local" > "$T/nl.txt"; then ok "unit net-local ($(tail -n 1 "$T/nl.txt"))"
    else no "unit net-local" "$(grep FAILED "$T/nl.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    # the first start's pages: a new version "lives" only once a page is on the screen
    if CC="$CC" "$R/tools/ci/firstrun-present-test.sh" "$T/fp" > "$T/fp.txt" 2>&1; then ok "unit firstrun-present ($(tail -n 1 "$T/fp.txt"))"; else no "unit firstrun-present" "$(grep -E 'FAILED|error' "$T/fp.txt" | head -3 | tr '\n' ' ')"; fi
    # the message window of talks: every mix of the settings, and the start values are the game's own
    if "$CC" -std=gnu11 -O1 -Wall -o "$T/talkbox" "$R/tools/ci/talkbox-test.c" && "$T/talkbox" > "$T/tb.txt"; then ok "unit talkbox ($(tail -n 1 "$T/tb.txt"))"
    else no "unit talkbox" "$(grep FAIL "$T/tb.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    # the text of talks letter by letter: the same speed at every frame rate, whole letters, a press shows the rest
    if "$CC" -std=gnu11 -O1 -Wall -o "$T/talktype" "$R/tools/ci/talktype-test.c" && "$T/talktype" > "$T/tt.txt"; then ok "unit talktype ($(tail -n 1 "$T/tt.txt"))"
    else no "unit talktype" "$(grep FAIL "$T/tt.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    # a finger's quick tap reaches the game, however late it looks
    if "$CC" -std=gnu11 -O1 -Wall -o "$T/touchq" "$R/tools/ci/touchq-test.c" && "$T/touchq" > "$T/tq.txt"; then ok "unit touchq ($(tail -n 1 "$T/tq.txt"))"
    else no "unit touchq" "$(grep FAIL "$T/tq.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    # the update's version numbers: never an older one, never one with a suffix
    if "$CC" -std=gnu11 -O1 -Wall -DFFD_APP_VERSION='"0.9.6"' -o "$T/update-ver" "$R/tools/ci/update-ver-test.c" "$R/src/host/update_ver.c" && "$T/update-ver" > "$T/uv.txt"; then ok "unit update-ver ($(tail -n 1 "$T/uv.txt"))"
    else no "unit update-ver" "$(grep FAILED "$T/uv.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    if "$CC" -std=gnu11 -O1 -Wall -o "$T/update-list" "$R/tools/ci/update-list-test.c" "$R/src/host/update_list.c" "$R/src/host/update_ver.c" && "$T/update-list" > "$T/ul.txt"; then ok "unit update-list ($(tail -n 1 "$T/ul.txt"))"
    else no "unit update-list" "$(grep FAILED "$T/ul.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    M="$R/src/third_party/monocypher"  # what the update asks for and believes, with a made-up GitHub
    if mkdir -p "$T/hkj" && { echo '#define FFD_TEST_HOOKS 1' > "$T/hkj/ffd_testhooks.h"; printf '#define FFD_PACK_ON 0\n#define FFD_PACK_SIZE 0\n' > "$T/hkj/ffd_packsrc.h"; } &&
        "$CC" -std=gnu11 -O1 -Wall -I"$T/hkj" -I"$R/src/runtime" -o "$T/update-job" "$R/tools/ci/update-job-test.c" "$R"/src/host/{update_job,update_list,update_ver,update_sig,net_get}.c "$R/src/runtime/sha256.c" "$M/monocypher.c" "$M/monocypher-ed25519.c" && "$T/update-job" > "$T/uj.txt"; then ok "unit update-job ($(tail -n 1 "$T/uj.txt"))"
    else no "unit update-job" "$(grep FAILED "$T/uj.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    # the update's states, held at every point: presses, Cancel, the end of the game (needs pthread)
    case $(uname) in Linux|Darwin)
        if CC=$CC "$R/tools/ci/update-core-test.sh" "$T/uc" > "$T/uc.txt" 2>&1; then ok "update's states ($(tail -n 1 "$T/uc.txt"))"
        else no "update's states" "$(grep -E 'FAILED|error' "$T/uc.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi;; esac
    # the names an update may write, and the Linux package's unpacker with nasty archives (Linux only: it is not built elsewhere)
    if [ "$(uname)" = Linux ]; then
        if ! echo '#include <zlib.h>' | "$CC" -E - > /dev/null 2>&1; then skip "unit update-tar" "no zlib.h here: zlib1g-dev"
        elif mkdir -p "$T/tar" && "$CC" -std=gnu11 -O1 -Wall -o "$T/update-tar" "$R/tools/ci/update-tar-test.c" "$R/src/host/update_tar.c" "$R/src/host/update_name.c" -lz -lm && "$T/update-tar" "$T/tar" > "$T/ut.txt"; then ok "unit update-tar ($(tail -n 1 "$T/ut.txt"))"
        else no "unit update-tar" "$(grep FAILED "$T/ut.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
        # the swap, the guard and the way back, with a stand-in for the game
        if CC="$CC" bash "$R/tools/ci/update-linux-test.sh" "$T/swap" > "$T/ulx.txt" 2>&1; then ok "update's swap on Linux ($(tail -n 1 "$T/ulx.txt"))"; else no "update's swap on Linux" "$(grep FAIL "$T/ulx.txt" | head -3 | tr '\n' ' ')"; echo "--- all it said:"; tail -n 150 "$T/ulx.txt" | cut -c1-300; echo "---"; fi
        # the same with the updater that players have: the public versions' own source, from their tags (one run for versions whose updater is the same)
        old=$(git -C "$R" tag -l 'v[0-9]*' 2> /dev/null | grep -E '^v[0-9]+(\.[0-9]+){2,3}$' | sort -V | awk '$0 == "v0.9.6" { on = 1 } on'); seen=" "
        [ -n "$old" ] || skip "update from the public versions" "no tag v0.9.6 or later in this checkout: git fetch --tags"
        for o in $old; do
            mkdir -p "$T/old-$o" && git -C "$R" archive "$o" src tools/ci | tar -x -C "$T/old-$o" || { no "update from $o" "its source can't be read"; continue; }
            sum=$(cd "$T/old-$o" && cat src/host/update_{linux,tar,name,ver}.c src/host/update{,_linux,_tar,_ver}.h tools/ci/update-linux-toy.c | cksum | tr ' ' -); case $seen in *" $sum "*) echo "     update from $o: the same updater as the one before"; continue;; esac; seen="$seen$sum "
            if CC="$CC" OLD="$T/old-$o" bash "$R/tools/ci/update-linux-test.sh" "$T/swap-$o" > "$T/ulo.txt" 2>&1; then ok "update from $o on Linux ($(tail -n 1 "$T/ulo.txt"))"; else no "update from $o on Linux" "$(grep FAIL "$T/ulo.txt" | head -3 | tr '\n' ' ')"; tail -n 60 "$T/ulo.txt" | cut -c1-300; fi
            rm -rf "$T/swap-$o"
        done
        if CC="$CC" bash "$R/tools/ci/sign-release-test.sh" > "$T/srt.txt" 2>&1; then ok "sign-release.sh ($(grep -c "^PASS" "$T/srt.txt") cases)"; else no "sign-release.sh" "$(grep -E "^FAILED|error:" "$T/srt.txt" | head -3 | tr "\n" " ")"; fi
    fi
    # the update's signature: Monocypher's values, a .minisig file right and wrong in every way; the test key works only with test hooks
    r=; mkdir -p "$T/hk1"; echo '#define FFD_TEST_HOOKS 1' > "$T/hk1/ffd_testhooks.h"
    for h in cfg hk1; do "$CC" -std=gnu11 -O2 -Wall -o "$T/update-sig" -I"$T/$h" "$R/tools/ci/update-sig-test.c" "$R/src/host/update_sig.c" "$R/src/third_party/monocypher/monocypher.c" "$R/src/third_party/monocypher/monocypher-ed25519.c" && "$T/update-sig" > "$T/us-$h.txt" 2> /dev/null && r=$r+; done
    if [ "$r" = ++ ]; then ok "unit update-sig (twice; $(tail -n 1 "$T/us-cfg.txt"))"; else no "unit update-sig" "$(cat "$T"/us-*.txt | grep FAILED | head -3 | tr '\n' ' ')"; fi
    SUMS=(sha256sum -c --quiet); [ -n "$MAC" ] && SUMS=(shasum -a 256 -c -s)  # (the Mac's sha256sum is another program)
    if (cd "$R/src/third_party/monocypher" && grep -E '^[0-9a-f]{64}  ' PIN.txt | "${SUMS[@]}" > /dev/null 2>&1); then ok "Monocypher is unchanged"; else no "src/third_party/monocypher differs from its PIN.txt" ""; fi
    # the tests' switches FFD_NO_NET and FFD_NET_LOCAL_ONLY: what they refuse, and that every request passes them
    if "$CC" -std=gnu11 -O1 -Wall -o "$T/net-gate" -I"$T/cfg" -I"$R/src/runtime" "$R/tools/ci/net-gate-test.c" "$R/src/host/net_fetch.c" &&
        env -u FFD_NO_NET -u FFD_NET_LOCAL_ONLY "$T/net-gate" 0 > "$T/ng.txt" && env -u FFD_NET_LOCAL_ONLY FFD_NO_NET=1 "$T/net-gate" 2 >> "$T/ng.txt" && env -u FFD_NO_NET FFD_NET_LOCAL_ONLY=1 "$T/net-gate" 1 >> "$T/ng.txt" &&
        FFD_NO_NET=1 FFD_NET_LOCAL_ONLY=1 "$T/net-gate" 2 >> "$T/ng.txt" && env -u FFD_NET_LOCAL_ONLY FFD_NO_NET= "$T/net-gate" 2 >> "$T/ng.txt"; then ok "unit net-gate (5 runs, $(tail -n 1 "$T/ng.txt") in the last)"
    else no "unit net-gate" "$(grep FAILED "$T/ng.txt" 2> /dev/null | head -3 | tr '\n' ' ')"; fi
    n=$(grep -rlE '(^|[^A-Za-z_])net_sys_fetch *\(' "$R/src" | sed 's,.*/,,' | sort | tr '\n' ' ')  # each system's file, the header, and the one that calls it
    if [ "$n" = "net_android.c net_curl.c net_fetch.c net_fetch.h net_mac.m net_win.c " ]; then ok "every request passes the gate"; else no "net_sys_fetch is named elsewhere" "$n"; fi
    if echo '#include <curl/curl.h>' | "$CC" -E - > /dev/null 2>&1; then
        if "$CC" -w -fsyntax-only "$R/tools/ci/curl-opts.c"; then ok "curl's numbers"; else no "curl's numbers" "src/host/net_curl_opts.h differs from curl's own header"; fi
    else skip "curl's numbers" "no curl/curl.h here: libcurl4-openssl-dev"; fi
    # every row that asks has its question in v2_question, for both looks: no look has words of its own
    if grep -nE 'g_v2_cf == R_' "$R"/src/host/settings_*.inc "$R/src/host/settings_ui.c" > "$T/cf.txt"; then no "a question outside v2_question" "$(head -3 "$T/cf.txt" | tr '\n' ' ')"; else ok "the settings' questions stand in one place"; fi
    if bash "$R/tools/ci/hidewin-check.sh" > "$T/hw.txt" 2>&1; then ok "hidden test runs: $(sed -n 's/^PASS //p' "$T/hw.txt")"; else no "hidden test runs" "$(head -3 "$T/hw.txt" | tr '\n' ' ')"; fi
    if bash "$R/tools/pack/test-pack-source.sh" > "$T/ps.txt" 2>&1; then ok "pack-source.txt ($(tail -n 1 "$T/ps.txt"))"; else no "pack-source.txt" "$(grep FAILED "$T/ps.txt" | head -3 | tr '\n' ' ')"; fi
fi

if [ -n "$ARC" ]; then
    if python3 "$R/tools/ci/refuse-game.py" "$ARC" > "$T/rg.txt" 2>&1; then ok "refuse-game: $(tail -n 1 "$T/rg.txt")"; else no refuse-game "$(tail -n 3 "$T/rg.txt" | tr '\n' ' ')"; fi
    if python3 "$R/tools/pathcheck.py" "$ARC" > "$T/pc.txt" 2>&1; then ok "pathcheck"; else no pathcheck "$(tail -n 3 "$T/pc.txt" | tr '\n' ' ')"; fi
fi

echo "host-checks: $NP passed, $NF failed, $NS skipped"
[ $NF = 0 ]
