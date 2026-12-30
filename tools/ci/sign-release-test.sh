#!/usr/bin/env bash
# tools/sign-release.sh with a made-up release, a made-up gh and a made-up minisign: whole and signed passes, everything else is refused for its own reason.
# No network, no real key. tools/ci/host-checks.sh runs it (Linux). Exit 0 = all PASS
set -u
R=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; S=$T/src bad=0
M=$R/src/third_party/monocypher; "${CC:-cc}" -O1 -o "$T/sig-make" "$R/tools/ci/sig-make.c" $M/monocypher.c $M/monocypher-ed25519.c || exit 1
mkdir -p "$T/bin" $S/tools/pack $S/tools/ci $S/src/host $S/src/runtime $S/src/third_party
cp "$R/tools/sign-release.sh" $S/tools/; cp "$R/tools/pack/check-version.sh" $S/tools/pack/; echo '  set(FFD_RELEASE_VERSION "0.9.7")' > $S/CMakeLists.txt; cp "$R/tools/ci/sig-file.c" $S/tools/ci/; cp "$R"/src/host/update_sig.? $S/src/host/; cp "$R/src/runtime/testhooks.h" $S/src/runtime/; cp -r $M $S/src/third_party/
sed -i 's/k_keys\[2\] = {.*}/k_keys[2] = {"", ""}/' $S/src/host/update_sig.c
cat > "$T/bin/gh" <<'X'
#!/usr/bin/env bash
case "$1 $2" in
"api repos/ogdanimal/FFDimensions-Recomp/commits/"*) cat "$FAKE_REL.tag";;
"release view") [ -d "$FAKE_REL" ] || exit 1; echo "$3"; (cd "$FAKE_REL" && stat -c '%s %n' *);;
"release download") while [ "$1" != --dir ]; do shift; done; cp "$FAKE_REL"/* "$2"/;;
"release upload") cp "${!#}" "$FAKE_REL"/;;
*) echo "gh $*: not made up"; exit 9;; esac
X
cat > "$T/bin/minisign" <<'X'
#!/usr/bin/env bash
[ "$2" = -H ] && "$SIG_MAKE" "$(cat "$4")" "$6" > "$8"  # -S -H -s KEY -m FILE -x OUT -t COMMENT
X
chmod +x "$T"/bin/*; export SIG_MAKE=$T/sig-make PATH=$T/bin:$PATH FAKE_REL=$T/rel; K=$("$SIG_MAKE" 7 key); echo 7 > $T/k7; echo 8 > $T/k8
new() { rm -rf $T/rel; mkdir $T/rel; cd $T/rel; python3 "$T/packs.py" "${1:-}" "${2:-}"; echo "Short." > NOTES.txt; sha256sum -- * > SHA256SUMS; cd - > /dev/null; }
c() { local want=$1 what=$2; shift 2; out=$(cd $S && "$@" 2>&1); r=$?; [ $r = $want ] && echo "PASS $what ($(echo "$out" | grep -E '^(FAIL|NOT|ok   signed,|usage|v1)' | tail -1))" || { bad=1; echo "FAILED $what: exit $r, wanted $want"; echo "$out"; }; }
cat > "$T/packs.py" <<'X'
# four made-up packages; argv: one program that says something else, and what
import io, sys, tarfile, zipfile
odd, what = sys.argv[1:3]
def body(n): return b'\0x\0' + (what if n == odd else 'ffd-version: 0.9.7\0ffd-build: release').replace('\\0', '\0').encode() + b'\0y'
for f, names in (('windows-x64-v0.9.7.zip', ('F/ffd-0.9.7/ffd113.dll', 'F/ffd.exe')), ('macos-arm64-v0.9.7.zip', ('F.app/Contents/MacOS/ffd', 'F.app/Contents/Info.plist')), ('android-arm64-v0.9.7.apk', ('lib/arm64-v8a/libmain.so', 'lib/arm64-v8a/libffd113.so'))):
    with zipfile.ZipFile('FFDimensions-' + f, 'w') as z:
        for n in names:
            if not (n == odd and what == 'gone'): z.writestr(n, body(n))
with tarfile.open('FFDimensions-linux-x64-v0.9.7.tar.gz', 'w:gz') as t:
    for n in ('L/ffd', 'L/libffd113.so', 'L/README.txt'):
        i = tarfile.TarInfo(n); b = body(n); i.size = len(b); t.addfile(i, io.BytesIO(b))
X
SR=tools/sign-release.sh; G() { git -C $S -c user.name=t -c user.email=t@example.invalid "$@"; }; tagged() { G add -A; G commit -qm x --allow-empty; G rev-parse HEAD > $T/rel.tag; }; G init -q; tagged; export UNTESTED=1
new; c 1 "no key in the source: check stays not signed or says it" $SR sign v0.9.7 $T/k7
sed -i "s|k_keys\[2\] = {\"\", \"\"}|k_keys[2] = {\"\", \"$K\"}|" $S/src/host/update_sig.c
new; c 1 "the source is changed" $SR check v0.9.7; G commit -qam y; c 1 "the source is not the tag's" $SR check v0.9.7; tagged; UNTESTED= c 1 "sign without the tested files" $SR sign v0.9.7 $T/k7
new; c 3 "whole, not signed" $SR check v0.9.7
new; c 0 "signed with the right key" $SR sign v0.9.7 $T/k7; c 0 "check after it" $SR check v0.9.7; c 0 "signing again" $SR sign v0.9.7 $T/k7
new; c 1 "signed with another key" $SR sign v0.9.7 $T/k8; [ -e $T/rel/SHA256SUMS.minisig ] && { bad=1; echo "FAILED it was uploaded"; }
new; $SIG_MAKE 8 $T/rel/SHA256SUMS > $T/rel/SHA256SUMS.minisig; c 1 "another key's signature in the release" $SR check v0.9.7; c 0 "sign repairs it" $SR sign v0.9.7 $T/k7
new; $SIG_MAKE 7 $T/rel/SHA256SUMS > $T/rel/SHA256SUMS.minisig; echo x >> $T/rel/FFDimensions-linux-x64-v0.9.7.tar.gz; c 1 "a package changed" $SR check v0.9.7
new; echo x > $T/rel/extra.txt; c 1 "a file more" $SR check v0.9.7
new; rm $T/rel/NOTES.txt; c 1 "no notes" $SR check v0.9.7
new; rm $T/rel/FFDimensions-macos-arm64-v0.9.7.zip; c 1 "a package missing" $SR check v0.9.7
new; sed -i 2d $T/rel/SHA256SUMS; c 1 "the list lacks one" $SR check v0.9.7
new; echo "$(printf 0%.0s {1..64})  ../x" >> $T/rel/SHA256SUMS; c 1 "a path in the list" $SR check v0.9.7
new; c 1 "another version's packages" $SR check v0.9.8
new; head -c 5000 /dev/zero | tr '\0' a > $T/rel/NOTES.txt; (cd $T/rel; rm SHA256SUMS; sha256sum -- * > ../s; mv ../s SHA256SUMS); c 1 "notes too long" $SR check v0.9.7
new F/ffd.exe 'ffd-version: 0.9.7\0ffd-build: own'; c 1 "a program that is an own build" $SR check v0.9.7
new L/libffd113.so 'ffd-version: 0.9.6\0ffd-build: release'; c 1 "a library of the version before" $SR check v0.9.7
new F.app/Contents/MacOS/ffd nothing; c 1 "a program that says nothing" $SR check v0.9.7
new lib/arm64-v8a/libffd113.so gone; c 1 "a program is not in its package" $SR check v0.9.7
new; mkdir -p $T/tested; cp $T/rel/FFD* $T/tested/; c 3 "the tested ones" env TESTED=$T/tested $SR check v0.9.7; echo y >> $T/tested/FFDimensions-android-arm64-v0.9.7.apk; c 1 "not the tested ones" env TESTED=$T/tested $SR check v0.9.7
c 1 "a strange tag" $SR check 'v1;x'; c 1 "sign without a key file" $SR sign v0.9.7 /nowhere
# the real minisign, when it is here: a throw-away key without a password, made and gone in this folder
PATH=${PATH#*:}; if command -v minisign > /dev/null; then
    minisign -G -W -f -p $T/real.pub -s $T/real.key > /dev/null || bad=1; cp $T/bin/gh $T/gh; mkdir $T/b2; cp $T/bin/gh $T/b2/; PATH=$T/b2:$PATH
    sed -i "s|k_keys\[2\] = {.*}|k_keys[2] = {\"\", \"$(tail -1 $T/real.pub)\"}|" $S/src/host/update_sig.c; tagged; new
    c 0 "the real minisign $(minisign -v 2>&1 | tr -dc 0-9.): signed, and the game's check takes it" $SR sign v0.9.7 $T/real.key; c 0 "check after it" $SR check v0.9.7
    minisign -V -q -p $T/real.pub -m $T/rel/SHA256SUMS && echo "PASS minisign takes it, too" || { bad=1; echo "FAILED minisign -V"; }
    echo x >> $T/rel/SHA256SUMS.minisig; c 1 "a line more behind the real one" $SR check v0.9.7
else echo "SKIP the real minisign: not installed"; fi
exit $bad
