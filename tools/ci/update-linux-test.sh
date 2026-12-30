#!/usr/bin/env bash
# The update's swap, guard and way back on Linux (src/host/update_linux.c) with a stand-in for the game (update-linux-toy.c): every kind of end of the new version, a
# stop (as by a power cut) after every step, a second game, the player's own files. No network, no game.   update-linux-test.sh WORKDIR   (on a disk that can swap two folders)
# OLD=FOLDER: the source tree of a public version. The old stand-in is then built from it, so its updater and its guard meet the new version of this tree: that is what players do
set -u; exec 2> >(grep -vE "Segmentation fault|Aborted|Killed|Terminated" >&2); R=$(cd "$(dirname "$0")/../.." && pwd); W=${1:?WORKDIR}; CC=${CC:-cc}; bad=0 n=0; mkdir -p "$W"; W=$(cd "$W" && pwd); rm -rf "$W/b" "$W/t"; mkdir -p "$W/b/cfg" "$W/t"
echo '#define FFD_TEST_HOOKS 1' > "$W/b/cfg/ffd_testhooks.h"
OLD=${OLD:-$R}; [ -f "$OLD/src/host/update_linux.c" ] || { echo "FAIL no source in $OLD"; exit 1; }; echo "the old version's updater: $(cd "$OLD" && cat src/host/update_linux.c src/host/update_tar.c src/host/update_ver.c | cksum), the new one's: $(cd "$R" && cat src/host/update_linux.c src/host/update_tar.c src/host/update_ver.c | cksum)"
C() { local s=${S:-$R}; "$CC" -std=gnu11 -O1 -g -Wall -I"$W/b/cfg" "$@" "$s/tools/ci/update-linux-toy.c" "$s/src/host/update_linux.c" "$s/src/host/update_tar.c" "$s/src/host/update_name.c" "$s/src/host/update_ver.c" -lm; }
CO() { S=$OLD C "$@"; }
CO -DFFD_APP_VERSION='"0.9.6"' -o "$W/b/old" && C -DFFD_APP_VERSION='"0.9.7"' -o "$W/b/new" || { echo "FAIL it does not build"; exit 1; }
echo 'int needed(void) { return 1; }' > "$W/b/n.c"; "$CC" -shared -fPIC -o "$W/b/libneeded.so" "$W/b/n.c" && C -DTOY_NEEDS -DFFD_APP_VERSION='"0.9.7"' -o "$W/b/needs" -L"$W/b" -Wl,--no-as-needed -lneeded || exit 1
pack() { # PROGRAM VERSION OUT: a package with its files.txt; each version has a file of its own
  local t=FFDimensions-linux-x64-v$2 s=$W/b/$3; mkdir -p "$s/$t/deps/fonts" "$s/$t/only-$2"; cp "$W/b/$1" "$s/$t/ffd"; chmod 755 "$s/$t/ffd"; echo "readme $2" > "$s/$t/README.txt"; echo "font $2" > "$s/$t/deps/fonts/a.ttf"; echo x > "$s/$t/only-$2/x"; [ -z "${LIB:-}" ] || cp "$W/b/$LIB" "$s/$t/libffd113.so"
  (cd "$s/$t" && { find . -type f | sed 's,^\./,,'; echo files.txt; } | sort > "$W/b/list" && mv "$W/b/list" files.txt); (cd "$s/$t" && find . -type f -exec cksum {} + | sort) > "$W/b/$3.sum"; tar -C "$s" --owner=0 --group=0 -czf "$W/b/$3.tar.gz" "$t"; }
pack old 0.9.6 p6; pack new 0.9.7 p7; pack needs 0.9.7 p7needs; cp "$W/b/new" "$W/b/junk"; head -c 3000 /dev/urandom > "$W/b/junk"; pack junk 0.9.7 p7junk; pack old 0.9.7 p7old
echo "no library" > "$W/b/bad.so"; LIB=bad.so pack new 0.9.7 p7lib
echo 'int ffd113_main(void) { return 0; }' > "$W/b/n.c"; "$CC" -shared -fPIC -o "$W/b/less.so" "$W/b/n.c" && LIB=less.so pack new 0.9.7 p7less || exit 1
CO -DFFD_APP_VERSION='"0.9.6.1"' -o "$W/b/old61" && pack old61 0.9.6.1 p61 || exit 1
C -DFFD_APP_VERSION='"0.9.8"' -o "$W/b/new8" && pack new8 0.9.8 p8 || exit 1
export FFD_UPDATE_TEST_WAIT=3
no() {  # what is wrong, and all that tells why: on GitHub's machine nobody can look afterwards
  [ $bad != 0 ] || echo "(core dumps go to: $(cat /proc/sys/kernel/core_pattern 2>/dev/null), $(nproc) processors, load $(cut -d' ' -f1-3 /proc/loadavg))"
  echo "FAIL $T: $1"; bad=$((bad + 1)); [ -f "$D/log" ] && sed 's/^/     /' "$D/log" | tail -20
  echo "     beside the game: $(cd "$D" 2>/dev/null && ls -d game* | tr '\n' ' ') note: $(tr '\n' ' ' < "$D/game.update.txt" 2>/dev/null) running: $(procs | tr '\n' ' ')"; }
fresh() { # NAME: the old version in its folder, with files of the player's in it
  T=$1; n=$((n + 1)); D=$W/t/$n; mkdir -p "$D"; cp -a "$W/b/${FROM:-p6}"/* "$D/game"; mkdir -p "$D/game/my data/files" "$D/game/deps/mine"; echo save > "$D/game/my data/files/save.bin"; echo note > "$D/game/notes.txt"; echo own > "$D/game/deps/fonts/own.ttf"; echo m > "$D/game/deps/mine/m"; ln -s /nowhere "$D/game/link"; echo live > "$D/mode"; echo good > "$D/check"; export TOY=$D; }
# a start, and then until all of it is gone: the guard and the old version it opens run on after the program itself has ended (GitHub's machine, 12-30: two starts in a
# row met there, and the folder was tidied one start later than the test looked). BESIDE=1: another one is meant to run at the same time
go() { (cd "${CWD:-$D}" && exec "$D/game/ffd" "$@") > "$W/out" 2>&1; rc=$?; [ -n "${BESIDE:-}" ] || quiet; }
up() { go update "$W/b/${PKG:-p7}.tar.gz" 0.9.7 last; }
procs() { pgrep -f "^$D/game" ; pgrep -f -- "--update-guard $D/game"; }
quiet() { local i; for i in $(seq 600); do [ -z "$(procs)" ] && return; sleep 0.1; done; no "a process is left: $(procs | tr '\n' ' ')"; procs | xargs -r kill -9; }
is() { # VERSION(6|7) NOTE(gone|stays): the whole version in game, the player's files with it, and what stands beside it
  local v=$1 f; quiet
  (cd "$D/game" && while read -r f; do cksum "./$f"; done < files.txt | sort) 2>/dev/null | cmp -s - "$W/b/p$v.sum" || [ -n "${PKG:-}" ] || no "game is not the whole version 0.9.$v"
  grep -q "^readme 0.9.$v" "$D/game/README.txt" || no "game is not version 0.9.$v"
  [ "$(cat "$D/game/my data/files/save.bin" "$D/game/notes.txt" "$D/game/deps/fonts/own.ttf" "$D/game/deps/mine/m" 2>/dev/null | tr '\n' ' ')" = "save note own m " ] && [ -L "$D/game/link" ] || no "a file of the player's is not in game"
  if [ "$2" = gone ]; then [ -e "$D/game.update" ] && no "game.update is left"; [ -e "$D/game.update.txt" ] && no "the note is left"; else [ -e "$D/game.update.txt" ] || no "the note is gone"; [ -d "$D/game.update" ] || no "the way back is gone"; fi
  f=$(cd "$D" && ls -d game?* 2>/dev/null | grep -vxE 'game.update|game.update.txt' | tr '\n' ' '); [ -z "$f" ] || no "left over: $f"
  [ "$1$2" != 7gone ] || [ ! -e "$D/game/only-0.9.6" ] || no "a folder of the old version is left in game"; }
nosleep() { local p; for p in $(pgrep -x sleep); do { tr '\0' '\n' < /proc/$p/environ; } 2>/dev/null | grep -qx "TOY=$D" && kill $p; done; }  # the "browser" of mode child: only this case's own
has() { grep -q -- "$1" "$D/log" || no "the log has no '$1'"; }
hasnt() { grep -q -- "$1" "$D/log" && no "the log has '$1'"; }

fresh "the new version lives"; up; is 7 gone; has "0.9.7. start: back=0 pipe=1 fds=2 reopened=1 args=update,last cwd=$(basename "$D")"; has "0.9.7. lives"; go; has "0.9.7. start: back=0 pipe=0"
fresh "started from inside its folder"; CWD=$D/game up; is 7 gone; has "0.9.7. start: .* cwd=game"
fresh "lives after four seconds"; echo slow > "$D/mode"; up; is 7 gone
for m in exit3 segv abort child; do fresh "the new version ends: $m"; echo $m > "$D/mode"; up; is 6 gone; has "0.9.6. start: back=1 pipe=0 fds=[01] "; hasnt "lives"; nosleep; go; has "0.9.6. start: back=0"; done
fresh "it goes back inside its folder"; echo exit3 > "$D/mode"; CWD=$D/game up; is 6 gone; has "0.9.6. start: back=1 .* cwd=game"
fresh "a library is missing"; PKG=p7needs up; PKG=p7needs is 6 gone; has "try: "; hasnt "swap came back"
fresh "its own check says no"; echo bad > "$D/check"; up; is 6 gone; [ $rc = 12 ] || no "exit code $rc"; hasnt "0.9.7. start"
fresh "its own check ends with 0, as a program that does not know it"; echo zero > "$D/check"; up; is 6 gone; [ $rc = 12 ] || no "exit code $rc"
fresh "a library in it is damaged"; PKG=p7lib up; is 6 gone; [ $rc = 12 ] || no "exit code $rc"; has "libffd113.so"
fresh "the library in it lacks what the launcher needs"; PKG=p7less up; is 6 gone; [ $rc = 12 ] || no "exit code $rc"; has "libffd113.so lacks its entries"
fresh "the package holds another version than its name says"; PKG=p7old up; is 6 gone; [ $rc = 12 ] || no "exit code $rc"
fresh "its own check crashes"; echo crash > "$D/check"; up; is 6 gone; [ $rc = 12 ] || no "exit code $rc"
fresh "stopped during its own check"; echo hang > "$D/check"; TOY_STOP=1 up; is 6 gone; [ $rc = 12 ] || no "exit code $rc"
fresh "a program that is none"; PKG=p7junk up; PKG=p7junk is 6 gone; [ $rc = 12 ] || no "exit code $rc"
fresh "closed before it lived, then it lives"; echo close > "$D/mode"; up; is 7 stays; hasnt "back=1"; go; go; go; is 7 stays; echo live > "$D/mode"; go; is 7 gone
fresh "closed before it lived, then it crashes"; echo close > "$D/mode"; up; echo segv > "$D/mode"; go; is 6 gone; has "back=1"
bg() { echo ${1:-wait} > "$D/mode"; (cd "$D" && exec "$D/game/ffd" update "$W/b/p7.tar.gz" 0.9.7 last) > "$W/out" 2>&1 & for i in $(seq 600); do grep -q "0.9.7. start" "$D/log" 2>/dev/null && break; sleep 0.1; done; g=$(pgrep -f -- "--update-guard $D/game"); p=$!; [ -n "$g" ] || no "no guard"; }
fresh "ended by SIGTERM (Steam's Exit game), all at once"; bg; kill $p $g; is 7 stays; echo live > "$D/mode"; go; is 7 gone
fresh "killed by hand because it hangs, with the real 2 seconds"; unset FFD_UPDATE_TEST_WAIT; bg; export FFD_UPDATE_TEST_WAIT=3; kill -9 $p; is 6 gone; has "back=1"
fresh "power cut while it starts, then it lives"; bg; kill -9 $g $p; is 7 stays; echo live > "$D/mode"; go; is 7 gone
fresh "power cut twice while it starts"; bg; kill -9 $g $p; quiet; : > "$D/log"; (cd "$D" && exec "$D/game/ffd") > /dev/null 2>&1 & p=$!; for i in $(seq 300); do grep -q "0.9.7. start" "$D/log" && break; sleep 0.1; done; kill -9 $(pgrep -f -- "--update-guard $D/game") $p; quiet; go; is 6 gone; has "back=1"
fresh "the guard is gone, the new version goes on and lives"; echo slow > "$D/mode"; (cd "$D" && exec "$D/game/ffd" update "$W/b/p7.tar.gz" 0.9.7 last) > "$W/out" 2>&1 & for i in $(seq 600); do pgrep -f -- "--update-guard $D/game" > /dev/null && break; sleep 0.1; done; sleep 0.3; pkill -9 -f -- "--update-guard $D/game"; wait; is 7 gone
for c in 1 2 3 4 5 6 7 8 9; do for k in alone all; do for then in live exit3; do
  [ $c$k = 5all -o $c$k = 6all ] && continue  # (there the guard is the one that stops, and nothing else runs any more)
  fresh "stopped after step $c ($k), then: $then"; case $c in 5|6) echo exit3 > "$D/mode";; esac
  FFD_UPDATE_TEST_CUT=$c up; [ $k = all ] && procs | xargs -r kill -9; quiet; echo $then > "$D/mode"
  [ -x "$D/game/ffd" ] && [ -s "$D/game/files.txt" ] || no "no whole version stands there"
  go; quiet; go; quiet; go; case $c$then in 1*|2*) v=6;; 5*|6*) v=6;; 7*|9*) v=7;; *live) v=$(grep -q "^readme 0.9.7" "$D/game/README.txt" && echo 7 || echo 6);; *) v=6;; esac; is $v gone
done; done; done
fresh "a second game from the same folder"; echo hold > "$D/mode"; "$D/game/ffd" > /dev/null 2>&1 & for i in $(seq 300); do grep -q "start: " "$D/log" 2>/dev/null && break; sleep 0.05; done; BESIDE=1 up; [ $rc = 10 ] || no "exit code $rc"; wait; is 6 gone; has "can: 4"
fresh "a second start while the first one has just unpacked"; (cd "$D" && TOY_PAUSE=1 exec "$D/game/ffd" update "$W/b/p7.tar.gz" 0.9.7 last) > "$W/out" 2>&1 & for i in $(seq 600); do grep -q "unpack: 0" "$D/log" 2>/dev/null && break; sleep 0.05; done; "$D/game/ffd" > /dev/null 2>&1; [ -x "$D/game.update/ffd" ] || no "the second start took the new version away"; has "is left to it"; wait; is 7 gone; has "0.9.7. lives"
fresh "a second start while the new version has not lived yet, and that one is closed"; bg; echo close > "$D/mode"; "$D/game/ffd" > /dev/null 2>&1; [ "$(pgrep -fc -- "--update-guard $D/game")" = 1 ] || no "not one guard"; kill -9 $p; is 6 gone; has "back=1"
fresh "a second start is closed, then power cut twice: the count is the watched start's alone"; bg; echo close > "$D/mode"; "$D/game/ffd" > /dev/null 2>&1; kill -9 $g $p; quiet; echo wait > "$D/mode"; : > "$D/log"; (cd "$D" && exec "$D/game/ffd") > /dev/null 2>&1 & p=$!; for i in $(seq 600); do grep -q "0.9.7. start" "$D/log" && break; sleep 0.1; done; kill -9 $(pgrep -f -- "--update-guard $D/game") $p; quiet; echo close > "$D/mode"; go; is 6 gone; has "back=1"
fresh "a second start lives while the first one hangs"; bg; echo live > "$D/mode"; "$D/game/ffd" > /dev/null 2>&1; has "0.9.7. lives"; kill -9 $p; is 7 gone; hasnt "back=1"
fresh "no right to write beside the folder"; chmod 555 "$D"; rm -f "$W/t/log"; TOY=$W/t up; chmod 755 "$D"; mv "$W/t/log" "$D/log"; [ $(id -u) = 0 ] || { [ $rc = 10 ] || no "exit code $rc"; has "can: 1"; }; is 6 gone
fresh "something of the player's has the name we need"; mkdir "$D/game.update"; echo mine > "$D/game.update/mine"; up; [ $rc = 10 ] || no "exit code $rc"; [ "$(cat "$D/game.update/mine")" = mine ] || no "it was touched"; rm -r "$D/game.update"; is 6 gone
fresh "no files.txt: not a package of ours"; rm "$D/game/files.txt"; up; [ $rc = 10 ] || no "exit code $rc"; [ -e "$D/game.update" ] && no "game.update is left"
fresh "a file of the player's where the new version has one"; mkdir "$D/game/only-0.9.7"; echo mine > "$D/game/only-0.9.7/x"; up; quiet; [ "$(cat "$D/game.your-files-1/only-0.9.7/x" 2>/dev/null)" = mine ] || no "it is lost"; grep -qx x "$D/game/only-0.9.7/x" || no "the new version's file is not there"; [ -e "$D/game.update" ] && no "game.update is left"
fresh "the package is cut off"; head -c 20000 "$W/b/p7.tar.gz" > "$W/b/half.tar.gz"; PKG=half up; PKG= ; [ $rc = 11 ] || no "exit code $rc"; is 6 gone
fresh "the folder's name has a space"; mv "$D/game" "$D/game two"; (cd "$D" && "$D/game two/ffd" update "$W/b/p7.tar.gz" 0.9.7 last); quiet; mv "$D/game two" "$D/game"; is 7 gone
# a launcher's folder: the player starts the game in it directly, it updates itself, and later the launcher puts a release of its own over it. Its rule (RecompLauncher,
# install.rs): each file of the new release comes in by a rename; each file its LAST release brought goes, when the new one has none and it is as it was brought
record() { (cd "$W/b/$1"/* && find . -type f -exec cksum {} + | sort) > "$D/launcher.record"; echo "installed $1" > "$D/game/launcher.json"; mkdir -p "$D/game/.launcher"; echo state > "$D/game/.launcher/state"; }
launcher() { # PACKAGE
  local s c f; s=$(echo "$W/b/$1"/*); (cd "$s" && find . -type f) | while read -r f; do mkdir -p "$(dirname "$D/game/$f")"; cp "$s/$f" "$D/game/$f.part"; mv -f "$D/game/$f.part" "$D/game/$f"; done
  while read -r c; do f=${c#* }; f=${f#* }; [ -e "$s/$f" ] || { [ "$(cd "$D/game" && cksum "$f" 2>/dev/null)" = "$c" ] && rm "$D/game/$f"; }; done < "$D/launcher.record"; record "$1"; }
its() { [ "$(cat "$D/game/launcher.json" "$D/game/.launcher/state" 2>/dev/null | tr '\n' ' ')" = "installed $1 state " ] || no "the launcher's own files are not in game"; }
whole() { quiet; (cd "$D/game" && while read -r f; do cksum "./$f"; done < files.txt | sort) 2>/dev/null | cmp -s - "$W/b/p$1.sum" || no "game is not the whole version 0.9.$1"; f=$(cd "$D" && find . -path './game?*' ! -path './game/*' ! -type d ! -path './game.your-files-1/launcher.json' | tr '\n' ' '); [ -z "$f" ] || no "left over: $f"; }  # (its older launcher.json, cut off before it came along: kept, never written over the newer one)
for v in 7 8 6; do fresh "a launcher's folder: it updates itself, then the launcher brings 0.9.$v"; record p6; up; is 7 gone; its p6; launcher p$v; whole $v; its p$v; : > "$D/log"; go; whole $v; has "0.9.$v. start: back=0"; hasnt "can: [1-9]"; done
fresh "a launcher's folder: older again, then it updates itself once more"; record p6; up; is 7 gone; launcher p6; up; quiet; grep -q "^readme 0.9.7" "$D/game/README.txt" || no "no second update"; its p6; [ "$(cat "$D/game/only-0.9.7/x")" = x ] || no "a file is not there"; [ -z "$(cd "$D" && ls -d game?* 2>/dev/null)" ] || no "left beside it: $(cd "$D" && ls -d game?*)"
for v in 7 8 6; do fresh "the launcher brings 0.9.$v while the new version has not lived yet"; record p6; echo close > "$D/mode"; up; is 7 stays; echo live > "$D/mode"; launcher p$v; go; go; whole $v; its p$v; done
for v in 7 8 6; do for c in 2 3 8; do fresh "power cut at step $c, then the launcher brings 0.9.$v"; record p6; FFD_UPDATE_TEST_CUT=$c up; quiet; launcher p$v; go; go; whole $v; [ "$(cat "$D/game/my data/files/save.bin" "$D/game/notes.txt" 2>/dev/null | tr '\n' ' ')" = "save note " ] || no "a file of the player's is not in game"; done; done
fresh "a note that fits no version, then an update"; record p6; echo close > "$D/mode"; up; is 7 stays; launcher p8; echo live > "$D/mode"; go; [ -e "$D/game.update" ] && no "the old folder blocks every later update"; quiet
# the same with Quiver's rule (apps/launcher/src-tauri/src/install.rs, merge): each file in by a rename, in no order, nothing is ever taken away, .quiver-version last
C -DFFD_APP_VERSION='"0.9.9"' -o "$W/b/new9" || exit 1; pack new9 0.9.9 p9
quiver() { local s f; s=$(echo "$W/b/$1"/*); (cd "$s" && find . -type f) | while read -r f; do mkdir -p "$(dirname "$D/game/$f")"; cp "$s/$f" "$D/new.part"; mv -f "$D/new.part" "$D/game/$f"; done; echo "$1" > "$D/game/.quiver-version"; }
quivers() { [ "$(cat "$D/game/.quiver-version" 2>/dev/null)" = "$1" ] || no ".quiver-version is not in game, or not the last one"; [ "$(cat "$D/game/my data/files/save.bin" "$D/game/notes.txt" 2>/dev/null | tr '\n' ' ')" = "save note " ] || no "a file of the player's is not in game"; }
qwhole() { quiet; (cd "$D/game" && while read -r f; do cksum "./$f"; done < files.txt | sort) 2>/dev/null | cmp -s - "$W/b/$1.sum" || no "game is not the whole version of $1"; f=$(cd "$D" && find . -path './game?*' ! -path './game/*' ! -type d ! -path './game.your-files-1/.quiver-version' | tr '\n' ' '); [ -z "$f" ] || no "left over: $f"; }
up9() { go update "$W/b/${1:-p9}.tar.gz" 0.9.${2:-9} last; }
for v in 7 8 6; do
  fresh "Quiver's folder: it updates itself, then Quiver brings 0.9.$v, then it updates itself again"; echo p6 > "$D/game/.quiver-version"; up; is 7 gone; quivers p6; quiver p$v; go; qwhole p$v; quivers p$v; up9; qwhole p9; quivers p$v
  fresh "Quiver brings 0.9.$v while the new version has not lived yet"; echo p6 > "$D/game/.quiver-version"; echo close > "$D/mode"; up; is 7 stays; echo live > "$D/mode"; quiver p$v; go; go; qwhole p$v; quivers p$v; up9; qwhole p9; quivers p$v
  for c in 2 3 8; do fresh "power cut at step $c, then Quiver brings 0.9.$v"; echo p6 > "$D/game/.quiver-version"; FFD_UPDATE_TEST_CUT=$c up; quiet; quiver p$v; go; go; qwhole p$v; quivers p$v; up9; qwhole p9; quivers p$v; done
done
# a launcher cut off in the middle: the program and the 1.1.3 library are of two versions, and files.txt is one of the two
for v in 6 8 9; do c=C; [ $v = 6 ] && c=CO; $c -shared -fPIC -DFFD_APP_VERSION="\"0.9.$v\"" -o "$W/b/lib$v.so" || exit 1; done
withlib() { local s; s=$(echo "$W/b/$1"/*); cp "$W/b/lib$2.so" "$s/libffd113.so"; (cd "$s" && { cat files.txt; echo libffd113.so; } | sort -u > "$W/b/list" && mv "$W/b/list" files.txt && find . -type f -exec cksum {} + | sort) > "$W/b/$1.sum"; tar -C "$W/b/$1" --owner=0 --group=0 -czf "$W/b/$1.tar.gz" "${s##*/}"; }
withlib p6 6; withlib p8 8; withlib p9 9
mix() { local s f; s=$(echo "$W/b/p8"/*); echo p6 > "$D/game/.quiver-version"; for f in $1; do cp "$s/$f" "$D/new.part"; mv -f "$D/new.part" "$D/game/$f"; done; }  # FILES of 0.9.8 that are in already, over 0.9.6
nothing() { quiet; f=$(cd "$D" && ls -d game?* 2>/dev/null | tr '\n' ' '); [ -z "$f" ] || no "left over: $f"; }
for m in ffd libffd113.so "ffd files.txt" "libffd113.so files.txt"; do for e in "" 1; do for t in 8 9; do
  o=8; case "$m-$e" in ffd*-1|lib*-) o=6;; esac; [ $o = 8 ] && [ $t = 8 ] && continue  # (the half that runs is 0.9.8 already: nothing newer to offer)
  [ -z "$e" ] && unset TOY_113 || export TOY_113=1; N="cut off in Quiver's copy (in: $m), ${e:+1.1.3 }updates itself to 0.9.$t"
  fresh "$N"; mix "$m"; up9 p$t $t; go; qwhole p$t; quivers p6; nothing
  fresh "$N, which crashes"; mix "$m"; echo segv > "$D/mode"; (timeout -s KILL 20 env TOY="$D" "$D/game/ffd" update "$W/b/p$t.tar.gz" 0.9.$t last) > "$W/out" 2>&1; for i in $(seq 200); do [ -z "$(procs)" ] && break; sleep 0.1; done; pkill -KILL -f "^$D/game" && no "it goes round and round"; [ "$(grep -c "start: " "$D/log")" -le 4 ] || no "$(grep -c "start: " "$D/log") starts"; [ $t = 8 ] || has "start: back=1"; echo live > "$D/mode"; go; nothing; quivers p6; up9; qwhole p9; quivers p6; nothing
  for c in 1 2 3 5 6 7 9; do fresh "$N, power cut at step $c"; mix "$m"; FFD_UPDATE_TEST_CUT=$c up9 p$t $t; quiet; go; go; nothing; quivers p6; up9; qwhole p9; quivers p6; nothing; done
done; done; done; unset TOY_113
# beside the game lies something that the game did not make: another user's, or out of an archive. Nothing is started, moved or deleted, whatever it says
stranger() { # FOLDER: a whole "game" of somebody else's
  mkdir -p "$1/deps"; printf '#!/bin/sh\necho STRANGER >> "%s/log"\n' "$D" > "$1/ffd"; chmod 755 "$1/ffd"; echo bad > "$1/deps/planted"; echo bad > "$1/planted"; printf 'deps/x\nffd\nfiles.txt\n' > "$1/files.txt"; }
note() { printf 'step=%s\nstarts=2\nclosed=0\nswaps=1\nfrom=%s\nto=%s\nword=%s\nend\n' "$1" "$2" "$3" "$4" > "$D/game.update.txt"; }
tree() { (cd "$D" && find game* \( -type f -exec cksum {} + \) -o -printf '%y %p %l\n' | sort); }
alone() { quiet; tree > "$W/after"; cmp -s "$W/before" "$W/after" || no "something was changed: $(diff "$W/before" "$W/after" | head -3 | tr '\n' ' ')"; hasnt STRANGER; has "start: back=0"; }
A=0123456789abcdef0123456789abcdef B=fedcba9876543210fedcba9876543210
for s in 1 2 3 4; do for v in "0.9.5 0.9.6" "0.9.6 0.9.7" "0.9.4 0.9.5"; do for w in none beside other; do
  fresh "a stranger's folder and note (step $s, $v, word: $w)"; stranger "$D/game.update"; note $s $v $A
  [ $w = none ] || echo "$A old" > "$D/game.update/.ffd-update"; [ $w != other ] || echo "$B new" > "$D/game/.ffd-update"; tree > "$W/before"; go; go; alone; has "left alone"; : > "$D/log"; up; has "can: 1[0-9]*"; hasnt "unpack"; [ -e "$D/game.update/planted" ] || no "the stranger's folder is gone"; done; done; done
fresh "an old note, as before the word"; stranger "$D/game.update"; printf 'step=2\nstarts=2\nclosed=0\nfrom=0.9.5\nto=0.9.6\nend\n' > "$D/game.update.txt"; tree > "$W/before"; go; go; alone
fresh "a stranger's folder without a note"; stranger "$D/game.update"; echo "$A old" > "$D/game.update/.ffd-update"; tree > "$W/before"; go; alone
fresh "a note without a folder"; note 2 0.9.5 0.9.6 $A; tree > "$W/before"; go; go; alone
half() { fresh "$1"; echo close > "$D/mode"; up; is 7 stays; w=$(cut -d' ' -f1 "$D/game/.ffd-update"); [ ${#w} = 32 ] || no "no word"; echo segv > "$D/mode"; : > "$D/log"; }  # 0.9.7 stands, not proven, and will crash
for k in none other new link; do half "in the middle of an update the folder beside it is exchanged (its word: $k)"; mv "$D/game.update" "$D/away"; stranger "$D/there"
  case $k in none) mv "$D/there" "$D/game.update";; other) echo "$B old" > "$D/there/.ffd-update"; mv "$D/there" "$D/game.update";; new) echo "$w new" > "$D/there/.ffd-update"; mv "$D/there" "$D/game.update";; link) echo "$w old" > "$D/there/.ffd-update"; ln -s "$D/there" "$D/game.update";; esac
  tree > "$W/before"; go; go; go; alone; grep -q "^readme 0.9.7" "$D/game/README.txt" || no "not 0.9.7"; done
half "in the middle of an update all of it belongs to another user"; tree > "$W/before"; FFD_UPDATE_TEST_UID=54321 go; alone
half "the note is a link, the words fit"; echo live > "$D/mode"; mv "$D/game.update.txt" "$D/n"; ln -s "$D/n" "$D/game.update.txt"; go; is 7 gone; [ -s "$D/n" ] || no "the file behind the link is touched"
half "the note can't be read, the words fit"; echo live > "$D/mode"; echo rubbish > "$D/game.update.txt"; go; is 7 gone
half "where the note is written lies a link to a file of the player's"; echo mine > "$D/mine"; ln -s "$D/mine" "$D/game.update.txt.new"; go; quiet; [ "$(cat "$D/mine")" = mine ] || no "the player's file was written over"
# the player copies or moves the game in the middle of an update: two folders with the same word
half "the game's folder is moved away"; mkdir "$D/other"; mv "$D/game" "$D/other/game"; echo live > "$D/mode"; (cd "$D" && "$D/other/game/ffd") > "$W/out" 2>&1; has "0.9.7. start: back=0"; [ -d "$D/game.update" ] && [ -e "$D/game.update.txt" ] || no "what lies at the old place is touched"; [ "$(cat "$D/other/game/notes.txt")" = note ] || no "a file is not there"
half "the game's folder is copied, the first one crashes"; mkdir "$D/other"; cp -a "$D/game" "$D/other/game"; go; quiet; is 6 gone; has "going back to 0.9.6"; echo live > "$D/mode"; (cd "$D" && "$D/other/game/ffd") > "$W/out" 2>&1; has "0.9.7. start: back=0"; [ "$(ls "$D/other")" = game ] || no "something new beside the copy"
half "all is copied together, both crash"; mkdir "$D/other"; cp -a "$D"/game* "$D/other/"; go; quiet; is 6 gone; (cd "$D" && "$D/other/game/ffd") > "$W/out" 2>&1; for i in $(seq 600); do pgrep -f "$D/other/game" > /dev/null || break; sleep 0.1; done; grep -q "^readme 0.9.6" "$D/other/game/README.txt" || no "the copy did not go back"; [ "$(ls "$D/other")" = game ] || no "left over at the copy: $(ls "$D/other" | tr '\n' ' ')"
half "an old copy is put back over the new version"; rm -r "$D/game"; cp -a "$D/game.update" "$D/game"; tree > "$W/before"; go; alone
# the hard limit: a note allows three swaps, however wrong all the rest is
half "no swap is left"; sed -i 's/^swaps=.*/swaps=3/' "$D/game.update.txt"; go; go; go; quiet; grep -q "^readme 0.9.7" "$D/game/README.txt" || no "swapped once more"; has "no more swaps"; [ "$(grep -c "start: " "$D/log")" = 3 ] || no "$(grep -c "start: " "$D/log") starts"; has "start: back=1"; echo live > "$D/mode"; go; is 7 gone
half "the note can't be written: no swap"; [ $(id -u) = 0 ] || { mkdir "$D/game.update.txt.new" "$D/game.update.txt.new/x"; go; quiet; grep -q "^readme 0.9.7" "$D/game/README.txt" || no "swapped without a note"; hasnt "going back"; rm -r "$D/game.update.txt.new"; go; go; quiet; is 6 gone; }
fresh "the game's folder belongs to another user"; FFD_UPDATE_TEST_UID=54321 up; [ $rc = 10 ] || no "exit code $rc"; has "belongs to another user"; hasnt "unpack"; quiet; [ -z "$(cd "$D" && ls -d game?* 2>/dev/null)" ] || no "something is left beside it"
half "a new game is unpacked beside what is left of an update"; rm -r "$D/game"; cp -a "$W/b/p6/FFDimensions-linux-x64-v0.9.6" "$D/game"; tree > "$W/before"; up; has "left: game.update, game.update.txt"; hasnt "unpack"; tree > "$W/after"; cmp -s "$W/before" "$W/after" || no "something was changed"; rm -r "$D/game.update" "$D/game.update.txt"; echo live > "$D/mode"; up; quiet; grep -q "^readme 0.9.7" "$D/game/README.txt" || no "still blocked after both are gone"
[ "$(stat -c %a "$D/game.update.txt" 2>/dev/null || echo none)" = none ] || no "a note is left"; half "the note is for this user only"; [ "$(stat -c %a "$D/game.update.txt")" = 600 ] || no "mode $(stat -c %a "$D/game.update.txt")"
fresh "the crashed one still runs when the old one starts"; echo linger > "$D/mode"; up; has "0.9.6. start: back=1"; has "0.9.6. plays"; has "it goes later"; grep -q "^readme 0.9.6" "$D/game/README.txt" || no "not 0.9.6"; [ "$(cat "$D/game/my data/files/save.bin" "$D/game/notes.txt" | tr '\n' ' ')" = "save note " ] || no "a file of the player's is not in game"; : > "$D/log"; go; is 6 gone; has "0.9.6. start: back=0"; up; quiet; hasnt "can: [1-9]"
for z in 1 2 3; do half "two starts at once after a crash, and one more ($z)"; BESIDE=1 go; BESIDE=1 go; quiet; go; is 6 gone; done
fresh "empty folders left by a stop in the wrong moment"; mkdir "$D/game.update" "$D/game.update.try1" "$D/game.update.try2"; up; is 7 gone
fresh "a folder 300 levels deep on both sides"; q=deep; for i in $(seq 299); do q=$q/a; done; echo close > "$D/mode"; mkdir -p "$D/game/$q"; up; mkdir -p "$D/game.update/$q"; echo x > "$D/game.update/$q/x"; echo live > "$D/mode"; go; go; quiet; has "0.9.7. lives"; [ "$(find "$D" -name x -path '*deep*' | wc -l)" = 1 ] || no "the file in it is gone"
# from here on: the review of 0.9.6 (12-30). It hangs: closing it by force brings the old version back
back() { local f; (cd "$D/game.update" 2>/dev/null && while read -r f; do cksum "./$f"; done < files.txt | sort) 2>/dev/null | cmp -s - "$W/b/p6.sum" || no "the way back is not whole"; }
fresh "it hangs and doesn't listen to SIGTERM, then it is killed"; bg hang; kill $p; sleep 1; kill -0 $p 2>/dev/null || no "SIGTERM was enough"; hasnt "back=1"; kill -9 $p; is 6 gone; has "back=1"
fresh "it hangs, and a launcher ends the guard with it: the old one is back at the third start"; bg hang; kill $p $g; sleep 0.5; kill -9 $p; is 7 stays; : > "$D/log"
(cd "$D" && exec "$D/game/ffd") > /dev/null 2>&1 & p=$!; for i in $(seq 600); do grep -q "0.9.7. start" "$D/log" && break; sleep 0.1; done; kill $p $(pgrep -f -- "--update-guard $D/game"); sleep 0.5; kill -9 $p; is 7 stays; hasnt "back=1"; go; is 6 gone; has "back=1"
# nothing of the old version is deleted before the note says DONE, safe on the disk
fresh "it lives, the note can't be written, stopped after the first deletion; then it crashes"; echo nonote > "$D/mode"; FFD_UPDATE_TEST_CUT=9 up; quiet; rm -r "$D/game.update.txt.new"; echo exit3 > "$D/mode"; go; go; is 6 gone; has "going back to 0.9.6"
block() { mkdir -p "$D/game.update.txt.new/x"; }; free() { quiet; rm -r "$D/game.update.txt.new"; }  # in the way of every note
fresh "it lives, and no note can be written for three starts: all stays, then it is tidied up"; echo nonote > "$D/mode"; up; has "lives"; for z in 1 2 3; do free; is 7 stays; back; block; go; done; free; is 7 stays; back; hasnt "back=1"; echo live > "$D/mode"; go; is 7 gone; hasnt "back=1"
fresh "it lives, the note fails each time, but the game is closed properly"; echo nonote1 > "$D/mode"; up; for z in 1 2 3 4; do is 7 stays; back; go; done; is 7 stays; back; hasnt "back=1"; echo live > "$D/mode"; go; is 7 gone; hasnt "back=1"
# the one way that is left: it lives twice, just that note fails both times, and both times it ends without a word. Then the old version comes back, but a whole one
fresh "it lives, the note fails twice, and twice it is killed later"; echo nonote > "$D/mode"; up; free; go; free; echo live > "$D/mode"; go; is 6 gone; has "back=1"
cat > "$W/b/f.c" <<'X'
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
int fsync(int fd) { char p[600]; struct stat s; snprintf(p, sizeof p, "%s/nosync", getenv("TOY")); if (!fstat(fd, &s) && S_ISDIR(s.st_mode) && !access(p, F_OK)) { errno = EIO; return -1; } return (int)syscall(SYS_fsync, fd); }
X
"$CC" -shared -fPIC -o "$W/b/fsync.so" "$W/b/f.c" || exit 1
fresh "it lives, but the disk doesn't say that the note is safe"; echo nosync > "$D/mode"; LD_PRELOAD=$W/b/fsync.so up; is 7 stays; back; echo live > "$D/mode"; LD_PRELOAD=$W/b/fsync.so go; is 7 stays; back; rm -r "$D/nosync"; LD_PRELOAD=$W/b/fsync.so go; is 7 gone; hasnt "back=1"
fresh "a launcher brings another version, and the note can't be written"; record p6; echo close > "$D/mode"; up; is 7 stays; launcher p8; block; echo live > "$D/mode"; go; free; back; go; whole 8; its p8
fresh "stopped after the note, before the guard has its word: it has lived"; FFD_UPDATE_TEST_CUT=10 up; is 7 stays; hasnt "going back"; hasnt "back=1"; go; is 7 gone; hasnt "back=1"
fresh "updated, and then the next version with the new updater"; up; is 7 gone; up9 p8 8; qwhole p8; up9; qwhole p9; nothing
fresh "the same, and the next version crashes"; up; is 7 gone; echo exit3 > "$D/mode"; up9; quiet; is 7 gone; has "back=1"
for m in live exit3; do FROM=p61 fresh "from 0.9.6.1 by its number: $m"; echo $m > "$D/mode"; up; quiet; if [ $m = live ]; then is 7 gone; [ -e "$D/game/only-0.9.6.1" ] && no "a folder of the old version is left"; else grep -q "^readme 0.9.6.1$" "$D/game/README.txt" || no "not 0.9.6.1 again"; has "going back to 0.9.6.1"; nothing; fi; done
unset TOY; echo "$n cases, $bad wrong"; [ $bad = 0 ]
