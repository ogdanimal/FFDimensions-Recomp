#!/bin/bash
# One sanitizer run: route.sh OUTDIR EXE VERSION MODE SEED FRAMES [CUI] [EXTRA_ENV...]
#   env: MC_DATA = a data folder with the imported game(s) (only read: the game's files are linked, the art is copied),
#        MC_SAVE = a save.bin fixture, MC_JOBS_NICE (default 5)
# Prints one line: rc, ASan / UBSan report counts, FATAL lines. Reports (both sanitizers) are in OUTDIR/san.<pid>; summary: sum.py
O=$1 EXE=$2 VER=$3 MODE=$4 SEED=$5 FR=$6 CUI=${7:-on}; shift 7 2>/dev/null
HERE=$(cd "$(dirname "$0")" && pwd)
: "${MC_DATA:?}" "${MC_SAVE:?}"
rm -rf "${O:?}"; mkdir -p "$O/data/saves/files"
for d in v120 v113; do [ -d "$MC_DATA/$d/game" ] && mkdir -p "$O/data/$d" && ln -s "$(readlink -f "$MC_DATA/$d/game")" "$O/data/$d/game"; done
for d in custom pixel2010 previews; do [ -e "$MC_DATA/$d" ] && cp -rL "$MC_DATA/$d" "$O/data/$d"; done  # (copies: the program writes there, custom/groups.txt for one)
printf 'import=ffd-1.2.0\nimport_gen=ffd-1.2.0:2\nimport=ffd-1.1.3\nlast_version=%s\n' "$VER" > "$O/data/config.txt"
# the page "New pixel art" was shown already: else it lies over the start of the game, the route's keys go to it (A = get it from the internet) and no battle opens
: > "$O/data/.pack-asked-$(sed -n 's/^sha256=\(.\{12\}\).*/\1/p' "$HERE/../../release/pack-source.txt")"
cp "$MC_SAVE" "$O/s.bin"; cp "$MC_SAVE" "$O/data/saves/files/save.bin"
printf 'settings_version=3\nwidescreen=16:9\ncontroller_ui=%s\nmotion_smoothing=on\nvolume=0\npixel_mode=on\nencounter_rate=4x\n' "$CUI" > "$O/t.ini"
[ -n "${MC_INI:-}" ] && cp "$MC_INI" "$O/t.ini"  # MC_INI: a settings file to use instead (fuzz-settings.sh)
K="$(python3 "$HERE/monkey.py" "$MODE" "$SEED" "$FR" "$VER" $([ "$CUI" = auto ] && echo -t)) ${MC_EXTRA:-}"  # MC_EXTRA: more options, e.g. "--key 3000:quit:1"
[ -n "${MC_ROUTE:-}" ] && K=$(cat "$MC_ROUTE")  # MC_ROUTE: a file holding the options to use as they are (repeat or trim a route)
echo "route.sh $*: mode=$MODE seed=$SEED frames=$FR ver=$VER cui=$CUI" > "$O/route.txt"; echo "$K" >> "$O/route.txt"
D=$((2000 + (RANDOM % 9000))); while [ -e /tmp/.X11-unix/X$D ]; do D=$((D + 1)); done
Xvfb :$D -screen 0 1280x720x24 -nolisten unix -listen tcp 2>/dev/null & XP=$!; sleep 1
# (FFD_NO_NET, since 0.9.6, and the dead proxy for older ones: a route that finds its way to a download button must not fetch anything)
( cd "$O"; env -u DEBUGINFOD_URLS -u no_proxy -u NO_PROXY "$@" FFD_NO_NET=1 https_proxy=http://127.0.0.1:9 http_proxy=http://127.0.0.1:9 all_proxy=http://127.0.0.1:9 DISPLAY=127.0.0.1:$D SDL_VIDEO_DRIVER=x11 LP_NUM_THREADS=2 \
    ASAN_OPTIONS=detect_leaks=0:halt_on_error=0:log_path=$O/san:handle_segv=1:abort_on_error=0 \
    UBSAN_OPTIONS=print_stacktrace=1:log_path=$O/san:suppressions=$HERE/ubsan.supp \
    FFD_DATA_DIR=$O/data FFD_GAME_VERSION=$VER FFD_HIDDEN_WINDOW=1 FFD_NO_DIALOGS=1 FFD_NO_WINFIT=1 FFD_NO_PACE=1 FFD_NO_VSYNC=1 \
    FFD_FIXED_CLOCK=1 FFD113_FIXED_CLOCK=1 FFD_VIRTUAL_PAD=1 FFD_SETTINGS=$O/t.ini FFD_FREED_LOG=1 \
    timeout -s KILL ${MC_TIMEOUT:-1500} nice -n ${MC_NICE:-5} ${MC_PRELOAD:+env LD_PRELOAD=$MC_PRELOAD} "$EXE" --size 1280x720 --mute --volume 0 --run-unfocused --save "$O/s.bin" $K > log 2>&1; echo $? > rc )
kill $XP 2>/dev/null; wait $XP 2>/dev/null
opened=$(grep -ac 'script: battle formation' "$O/log") ignored=$(grep -ac 'script: battle .* ignored' "$O/log")
echo "$(basename "$O"): rc $(cat "$O/rc") | battles $opened opened, $ignored ignored | asan $(cat "$O"/san.* 2>/dev/null | grep -c 'ERROR: AddressSanitizer') | ubsan $(cat "$O"/san.* 2>/dev/null | grep -c 'runtime error') | $(grep -aE 'FATAL|UNIMPL' "$O/log" | head -2 | tr '\n' ' ')"
# a route with battles in it that opened none has checked nothing of them (the random ones may stand in a menu then)
[ "$MODE" != random ] && [ $opened = 0 ] && [ $ignored != 0 ] && echo "NO BATTLE: $(basename "$O") opened none of its battles, look at $O/log" | tee "$O/nobattle"
exit 0
