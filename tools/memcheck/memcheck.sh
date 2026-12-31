#!/bin/bash
# Memory checks of both game versions (docs/MEMORY-CHECKS.md). Ends with PASS or FAIL.
#   MC_DATA=<data folder with 1.2.0 and 1.1.3 imported> MC_SAVE=<a 1.2.0 save.bin fixture> tools/memcheck/memcheck.sh [--quick] [--no-build] [--jobs N]
# --quick: short routes (about 25 min on an idle 8-core PC); default: the full set (about 90 min). MC_OUT = where the runs go (default
# build/memcheck-runs; a few GB, use a disk, not a RAM /tmp). Windows and macOS: not supported (clang, Xvfb, LD_PRELOAD).
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd); HERE=$ROOT/tools/memcheck
QUICK=0 BUILD=1 JOBS=3
while [ $# -gt 0 ]; do case $1 in --quick) QUICK=1;; --no-build) BUILD=0;; --jobs) JOBS=$2; shift;; *) echo "unknown $1"; exit 2;; esac; shift; done
: "${MC_DATA:?MC_DATA: a data folder (config.txt, v120/, v113/) with both versions imported}" "${MC_SAVE:?MC_SAVE: a 1.2.0 save.bin fixture}"
export MC_DATA MC_SAVE
OUT=${MC_OUT:-$ROOT/build/memcheck-runs}; mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
SAN=$ROOT/build/san PLAIN=$ROOT/build/plain GM=$ROOT/build/guardmalloc.so
cd "$ROOT" || exit 2
if [ $BUILD = 1 ]; then
  echo "== build (ASan + UBSan, plain for guard malloc)"
  CC="-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=RelWithDebInfo -DFFD_TEST_HOOKS=ON"
  { cmake -S src/v113 -B build/v113-san -G Ninja $CC -DFFD_SANITIZE=address,undefined &&
    cmake --build build/v113-san --target ffd113 -j8 &&
    cmake -S . -B build/obj-san -G Ninja $CC -DFFD_SANITIZE=address,undefined -DFFD_BIN_DIR="$SAN" -DFFD_V113_DIR="$ROOT/build/v113-san" &&
    cmake --build build/obj-san --target ffd -j8 &&
    cmake -S . -B build/obj-plain -G Ninja $CC -DFFD_BIN_DIR="$PLAIN" -DFFD_WITH_V113=OFF &&
    cmake --build build/obj-plain --target ffd -j8 &&
    cmake -S . -B build/obj-tsan -G Ninja $CC -DFFD_SANITIZE=thread -DFFD_BIN_DIR="$ROOT/build/tsan" -DFFD_WITH_V113=OFF &&
    cmake --build build/obj-tsan --target ffd -j8 &&
    cc -O1 -g -shared -fPIC -o "$GM" "$HERE/guardmalloc.c" -ldl; } > "$OUT/build.log" 2>&1 || { echo "FAIL: build (see $OUT/build.log)"; exit 1; }
fi
for f in "$SAN/ffd" "$SAN/libffd113.so" "$PLAIN/ffd" "$ROOT/build/tsan/ffd" "$GM"; do [ -e "$f" ] || { echo "FAIL: $f missing (run without --no-build)"; exit 1; }; done
# runs use a frozen copy of the binaries (a rebuild during a run would change them)
EXE=$OUT/exe; rm -rf "$EXE"; mkdir -p "$EXE/san" "$EXE/plain" "$EXE/tsan"; cp "$ROOT/build/tsan/ffd" "$EXE/tsan/"; cp "$SAN/ffd" "$SAN/libffd113.so" "$EXE/san/"; cp "$PLAIN/ffd" "$EXE/plain/"
for d in san plain tsan; do mkdir -p "$EXE/$d/deps"; cp -r "$ROOT/build/deps/fonts" "$EXE/$d/deps/"; done  # without them the game draws no text, and no text code runs
rm -rf "$OUT"/run-*; FAILS=0

echo "== self-checks: each tool must report a planted read, or a clean run means nothing"
selfcheck() {  # NAME VERSION EXE ENV EXPECT [PRELOAD]
  local d=$OUT/run-self-$1; MC_TIMEOUT=300 MC_PRELOAD=${6:-} "$HERE/route.sh" "$d" "$3" "$2" random 1 8 on "$4" > /dev/null 2>&1
  if cat "$d"/san.* "$d/log" 2>/dev/null | grep -a -q "$5"; then echo "  ok    $1 reports its planted read"; else echo "  FAIL  $1 did NOT report its planted read"; FAILS=$((FAILS + 1)); fi
}
selfcheck asan-120 1.2.0 "$EXE/san/ffd" FFD_TEST_PLANT_UAF=1 'heap-use-after-free'
selfcheck asan-113 1.1.3 "$EXE/san/ffd" FFD_TEST_PLANT_GUEST_UAF=1 'use-after-poison'
selfcheck guard-120 1.2.0 "$EXE/plain/ffd" FFD_TEST_PLANT_UAF=1 'guardmalloc: signal' "$GM"
selfcheck tsan-120 1.2.0 "$EXE/tsan/ffd" FFD_TEST_PLANT_RACE=1 'data race.*plant_race'

echo "== routes ($([ $QUICK = 1 ] && echo quick || echo full), $JOBS at a time)"
if [ $QUICK = 1 ]; then F120=6000 F113=2600 SEEDS120="1 2" SEEDS113="1" QUITS120="1450 2100" QUITS113="" ; else F120=12000 F113=9000 SEEDS120="1 2 3 4 5 6" SEEDS113="1 2 3" QUITS120="1450 1700 1950 2100 2300 2800" QUITS113="4200 6500"; fi
JL=$OUT/jobs.txt; : > "$JL"
add() { printf '%q ' "$@" | sed 's/ $//' >> "$JL"; echo >> "$JL"; }  # (a trailing blank would continue the line for xargs)  # NAME EXE VER MODE SEED FRAMES CUI [env] ...   (MC_EXTRA=... : more options; MC_PRELOAD=... : guard malloc)
# (the script routes decide their own length: about 10,800 frames in 1.2.0, 14,100 in 1.1.3)
add run-120-script "$EXE/san/ffd" 1.2.0 script 1 100 on
add run-120-capture "$EXE/san/ffd" 1.2.0 capture 1 4500 on
add run-113-script "$EXE/san/ffd" 1.1.3 script 1 100 on
add run-120-title "$EXE/san/ffd" 1.2.0 title 1 100 on
for s in $SEEDS120; do add run-120-random-$s "$EXE/san/ffd" 1.2.0 random "$s" $F120 $([ $((s % 2)) = 0 ] && echo auto || echo on); done
for s in $SEEDS113; do add run-113-random-$s "$EXE/san/ffd" 1.1.3 random "$s" $F113 $([ $((s % 2)) = 0 ] && echo auto || echo on); done
# the window closed at a chosen frame (settings open, a battle starting, a picture copy pending, mid-battle)
for q in $QUITS120; do add run-120-quit-$q "$EXE/san/ffd" 1.2.0 capture 1 4500 on MC_EXTRA="--key $q:quit:1"; done
for q in $QUITS113; do add run-113-quit-$q "$EXE/san/ffd" 1.1.3 random 1 9000 on MC_EXTRA="--key $q:quit:1"; done
# a language change asked for while encounters start (the 12-22 crash)
add run-120-lang "$EXE/san/ffd" 1.2.0 capture 1 3500 on FFD_TEST_LANG_AT=1500:0:900
# other fixtures (shops, jobs, yes/no ...): MC_FIXTURES = a folder of <name>/save.bin
if [ -n "${MC_FIXTURES:-}" ]; then i=300; for fx in $(ls "$MC_FIXTURES"); do [ -f "$MC_FIXTURES/$fx/save.bin" ] && add run-120-fx-$fx "$EXE/san/ffd" 1.2.0 random $((i++)) 7000 on MC_SAVE="$MC_FIXTURES/$fx/save.bin"; done; fi
# damaged settings files (fuzz-settings.py): 1.2.0 for 1,500 frames each (to the title and the field), 1.1.3 for two
python3 "$HERE/fuzz-settings.py" "$OUT/ini" 1 > /dev/null
for f in $(ls "$OUT/ini" | head -$([ $QUICK = 1 ] && echo 4 || echo 12)); do add run-120-ini-$f "$EXE/san/ffd" 1.2.0 random 1 1500 on MC_INI="$OUT/ini/$f"; done
[ $QUICK = 0 ] && for f in ini-00 ini-09; do add run-113-ini-$f "$EXE/san/ffd" 1.1.3 random 1 2600 on MC_INI="$OUT/ini/$f"; done
add run-120-guard-capture "$EXE/plain/ffd" 1.2.0 capture 1 4500 on MC_PRELOAD="$GM"
[ $QUICK = 0 ] && add run-120-tsan "$EXE/tsan/ffd" 1.2.0 random 11 7000 auto TSAN_OPTIONS=halt_on_error=0
runjob() { local name=$1; shift; local dir=$OUT/$name; local a=() ex=()
  for x in "$@"; do case $x in MC_PRELOAD=*|MC_EXTRA=*|MC_SAVE=*|MC_INI=*) export "$x";; *) a+=("$x");; esac; done
  MC_TIMEOUT=${MC_TIMEOUT:-3000} "$HERE/route.sh" "$dir" "${a[@]}"; }
export -f runjob; export OUT HERE
xargs -P "$JOBS" -L 1 bash -c 'runjob "$@"' _ < "$JL"

echo "== summary"
DIRS=$(ls -d "$OUT"/run-1* 2>/dev/null | grep -v tsan)
python3 "$HERE/sum.py" $DIRS || FAILS=$((FAILS + 1))
[ -d "$OUT/run-120-tsan" ] && { python3 "$HERE/tsan-sum.py" "$OUT/run-120-tsan" || FAILS=$((FAILS + 1)); }
for d in $DIRS; do  # the guard run: a crash there is a report
  if grep -a -q 'guardmalloc: signal' "$d/log" 2>/dev/null; then echo "  GUARD $(basename "$d"): fault, see $d/log (addr2line -e ffd -f -C)"; FAILS=$((FAILS + 1)); fi
done
for d in $DIRS; do [ -s "$d/nobattle" ] && { echo "  FAIL  $(cat "$d/nobattle")"; FAILS=$((FAILS + 1)); }; done
for d in $DIRS; do grep -a -q 'download: request .* status 200' "$d/log" 2>/dev/null && { echo "  FAIL  $(basename "$d") fetched something from the internet"; FAILS=$((FAILS + 1)); }; done
if [ $FAILS = 0 ]; then echo "PASS (runs in $OUT)"; else echo "FAIL: $FAILS problem(s) (runs in $OUT)"; exit 1; fi
