#!/bin/bash
# check-release-apk.sh (worker M, owner 12-11): the last gate before an Android APK goes to players.
# usage: tools/android/check-release-apk.sh APK [EXPECTED_CERT_SHA256 | --any-cert | --worker-build]
#   The expected certificate defaults to the owner's release key (RELEASE_CERT below = DIGEST in sign-release-apk.sh; public);
#   --any-cert accepts any v2/v3 signer (test keys only: never for a package that goes to players).
#   --worker-build (M 12-25): a worker's own release-type build (gradlew assembleRecompRelease without the key, release/pack-source.txt emptied):
#     it may be unsigned (a signer, if there is one, is not compared), and the "New pixel art" words in packnews.h are not held against the
#     emptied address. Everything else is checked as always. The libraries must say "pack-download: off" and the APK must not ask for the
#     internet: a package with the download is refused, so this flag can never pass one that goes to players. The last line says
#     "PASS (worker build, not for players)". Without the flag nothing is different.
#   FFD_EXPECT_VERSION_CODE / FFD_EXPECT_VERSION_NAME override the expected version (default: defaultConfig in android/app/build.gradle).
# Exit 0 + "PASS ..." when the APK is fit to publish; otherwise one "FAIL: ..." line per problem and exit 1 (exit 2 = cannot run).
# Checks:
#   - android:testOnly is not set and android:debuggable is not true (a testOnly APK cannot be installed by players; AGP sets it for IDE runs);
#   - applicationId is exactly com.ffdimensions.recomp (not the .cov / .ref / .perf test apps);
#   - versionCode / versionName are present and match the expected values;
#   - signed with APK Signature Scheme v2 or v3 (apksigner), and the signer certificate's SHA-256 is the release key's (or EXPECTED_CERT_SHA256);
#   - the parts a player needs are in (Fable 4.2: without libffd113.so the launcher silently plays 1.2.0 only): lib/arm64-v8a/libmain.so,
#     libSDL3.so, libffd113.so; assets/THIRD-PARTY.txt naming dynarmic, mcl, oaknut and Boost (the 1.1.3 engine's notices); the fonts
#     assets/fonts/NotoSans-Regular.ttf, NotoSans{JP,KR,SC,TC}-Regular.otf, OFL.txt, OFL-CJK.txt;
#   - libmain.so and libffd113.so were built with the test hooks OFF (Fable R.1: testhooks.h's "ignored" message is in them);
#   - neither library holds the name "args.txt" (M 12-29): the test builds' script file, which could set any option and environment variable;
#   - both libraries name the version this package is for (tools/pack/check-version.sh; the 1.1.3 engine is built by itself and once kept an old number);
#   - the pixel art download (docs/orch/DOWNLOAD.md section 9): both libraries say what release/pack-source.txt says (tools/pack/check-marker.sh),
#     and the APK asks for the internet exactly when they say "on"; no clear text, no network security file;
#   - every file, not only the .so (Fable 4.4: classes.dex, resources.arsc, AndroidManifest.xml, assets, META-INF), has no build-machine
#     path or personal name: tools/pathcheck.py on the APK (raw bytes as ASCII / UTF-8 and UTF-16LE, the arsc / binary XML string pools);
#   - no libffd113spike.so (debug 1.1.3 JIT spike), no coverage build (cov / gen-cov markers in the .so strings), no game file (by name and by
#     the import hashes in config/ffd-*.sha256; config/deps.sha256 is our own pinned downloads, not game files), no build-machine path in the .so strings (/Users/, /home/<user>/, C:\, /private/tmp, /var/folders;
#     third-party CI paths /home/runner/work/ of prebuilt libraries such as Dawn are reported, not failed).
# Needs the Android build-tools (aapt2, apksigner): source ~/Android/env.sh first, or set FFD_BUILD_TOOLS.
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
APK=${1:-}; CERT=${2:-}
[ -n "$APK" ] && [ -f "$APK" ] || { echo "usage: $0 APK [EXPECTED_CERT_SHA256 | --any-cert | --worker-build]" >&2; exit 2; }
WORKER=0
# Fable 4.1: without a second argument the release key is required (before, any certificate passed)
RELEASE_CERT=91:6F:8D:79:B8:79:A4:66:BC:5C:9F:E9:A8:FB:51:01:BF:DF:65:46:F2:D3:D7:0D:22:AD:87:3C:7F:1D:94:88
if [ "$CERT" = "--worker-build" ]; then WORKER=1; CERT=""; echo "note: --worker-build: unsigned or any signer, emptied pack address; never for a package that goes to players"
elif [ "$CERT" = "--any-cert" ]; then CERT=""; echo "note: --any-cert: the signer is not checked against the release key (test keys only)"; elif [ -z "$CERT" ]; then CERT=$RELEASE_CERT; fi
BT=${FFD_BUILD_TOOLS:-}
if [ -z "$BT" ]; then for d in "$HOME/Android/build-tools"/*/ "$HOME/Android/Sdk/build-tools"/*/ "${ANDROID_HOME:-/nonexistent}/build-tools"/*/; do [ -x "$d/aapt2" ] && BT=${d%/}; done; fi
# FFD_BUILD_TOOLS may name a version only (e.g. 37.0.0): look it up under the SDKs above
if [ -n "$BT" ] && [ ! -d "$BT" ]; then for d in "$HOME/Android/build-tools/$BT" "$HOME/Android/Sdk/build-tools/$BT" "${ANDROID_HOME:-/nonexistent}/build-tools/$BT"; do [ -x "$d/aapt2" ] && { BT=$d; break; }; done; fi
AAPT2=${BT:+$BT/}aapt2; APKSIGNER=${BT:+$BT/}apksigner
command -v "$AAPT2" >/dev/null || { echo "aapt2 not found (source ~/Android/env.sh or set FFD_BUILD_TOOLS)" >&2; exit 2; }
WANT_ID=com.ffdimensions.recomp
GRADLE=$ROOT/android/app/build.gradle
WANT_VC=${FFD_EXPECT_VERSION_CODE:-$(sed -n 's/^ *versionCode \([0-9]*\).*/\1/p' "$GRADLE" | head -1)}
WANT_VN=${FFD_EXPECT_VERSION_NAME:-$(sed -n 's/^ *versionName "\(.*\)".*/\1/p' "$GRADLE" | head -1)}

FAILS=0; NOTES=()
fail() { echo "FAIL: $*"; FAILS=$((FAILS + 1)); }

# manifest flags
MAN=$("$AAPT2" dump xmltree --file AndroidManifest.xml "$APK" 2>/dev/null) || { echo "FAIL: cannot read AndroidManifest.xml"; exit 1; }
grep -q 'android:testOnly([^)]*)=true' <<<"$MAN" && fail "android:testOnly=true (players cannot install it; built from an IDE run or with -Pandroid.injected.testOnly=true)"
grep -q 'android:debuggable([^)]*)=true' <<<"$MAN" && fail "android:debuggable=true (a debug build, not assembleRecompRelease)"

# id and version
BADGE=$("$AAPT2" dump badging "$APK" 2>/dev/null | head -1)
ID=$(echo "$BADGE" | sed -n "s/.* name='\([^']*\)'.*/\1/p")
VC=$(echo "$BADGE" | sed -n "s/.* versionCode='\([^']*\)'.*/\1/p")
VN=$(echo "$BADGE" | sed -n "s/.* versionName='\([^']*\)'.*/\1/p")
[ "$ID" = "$WANT_ID" ] || fail "applicationId '$ID', expected exactly $WANT_ID (a test flavour?)"
[ -n "$VC" ] || fail "versionCode missing"
[ -n "$VN" ] || fail "versionName missing"
[ -n "$VC" ] && [ "$VC" != "$WANT_VC" ] && fail "versionCode $VC, expected $WANT_VC"
[ -n "$VN" ] && [ "$VN" != "$WANT_VN" ] && fail "versionName '$VN', expected '$WANT_VN'"

# signature
SIG=$("$APKSIGNER" verify -v --print-certs "$APK" 2>&1); SIGRC=$?
GOT=
if [ $SIGRC -ne 0 ] && [ $WORKER = 1 ]; then
  echo "note: not signed (worker build)"
elif [ $SIGRC -ne 0 ]; then
  fail "not signed / signature does not verify ($(echo "$SIG" | grep -m1 -i 'error\|does not' | cut -c1-120))"
else
  echo "$SIG" | grep -qE 'Verified using v(2|3) scheme.*: true' || fail "not signed with APK Signature Scheme v2 or v3"
  # every signer certificate line: older apksigner prints "Signer #1 certificate SHA-256 digest: ...", build-tools 37 on a v3-only
  # signature prints "V3.0 Signer: certificate SHA-256 digest: ..." (seen in CI run 49037334110 and tested locally 12-12)
  GOTS=$(echo "$SIG" | sed -n -E 's/^(V[0-9.]+ )?Signer[^:]*:? certificate SHA-256 digest: //p' | sort -u)
  GOT=$(echo "$GOTS" | head -1)
  [ -n "$GOT" ] || fail "no signer certificate digest in apksigner's output"
  [ "$(echo "$GOTS" | grep -c .)" -le 1 ] || fail "more than one signer certificate: $(echo $GOTS)"
  if [ -n "$CERT" ]; then
    want=$(echo "$CERT" | tr -d ': ' | tr 'A-F' 'a-f')
    [ "$GOT" = "$want" ] || fail "signer certificate SHA-256 $GOT, expected $want"
  fi
fi

# contents
TMP=$(mktemp -d "${TMPDIR:-/tmp}/ffdapk.XXXXXX"); trap 'rm -rf "$TMP"' EXIT
unzip -q -o "$APK" -d "$TMP/x" 2>/dev/null || { fail "cannot unzip"; }
LIST=$(cd "$TMP/x" && find . -type f | sed 's|^\./||' | sort)
echo "$LIST" | grep -q 'libffd113spike\.so$' && fail "contains libffd113spike.so (debug 1.1.3 JIT spike)"
# Fable 4.2: what a player needs is in
for f in lib/arm64-v8a/libmain.so lib/arm64-v8a/libSDL3.so lib/arm64-v8a/libffd113.so assets/THIRD-PARTY.txt assets/fonts/NotoSans-Regular.ttf \
         assets/fonts/NotoSansJP-Regular.otf assets/fonts/NotoSansKR-Regular.otf assets/fonts/NotoSansSC-Regular.otf assets/fonts/NotoSansTC-Regular.otf \
         assets/fonts/OFL.txt assets/fonts/OFL-CJK.txt; do
  echo "$LIST" | grep -qx "$f" || fail "missing $f$([ "$f" = lib/arm64-v8a/libffd113.so ] && echo ' (the 1.1.3 engine: the launcher would play 1.2.0 only)')"
done
# Fable R.1: built with the test hooks compiled out (FFD_TEST_HOOKS=OFF, the release build type). Only an OFF build carries testhooks.h's
# "ignored" message, so a hand build or a script edit that left them ON fails here.
for so in lib/arm64-v8a/libmain.so lib/arm64-v8a/libffd113.so; do
  [ -f "$TMP/x/$so" ] && ! LC_ALL=C grep -aqF 'this build has no test hooks (FFD_TEST_HOOKS=OFF)' "$TMP/x/$so" &&
    fail "$so was built with the test hooks ON (no FFD_TEST_HOOKS=OFF message): not a release build"
  [ -f "$TMP/x/$so" ] && LC_ALL=C grep -aqF 'args.txt' "$TMP/x/$so" && fail "$so reads args.txt (the test builds' script file, main_sdl.c)"
done
VERS=$(WANT=${WANT:-${FFD_EXPECT_VERSION_NAME:-}} "$ROOT/tools/pack/check-version.sh" "$TMP/x/lib/arm64-v8a/libmain.so" "$TMP/x/lib/arm64-v8a/libffd113.so" 2>&1) || fail "version: $(echo "$VERS" | head -1)"
[ $WORKER = 1 ] && export FFD_PACK_WORKER=1
MARK=$("$ROOT/tools/pack/check-marker.sh" "$TMP/x/lib/arm64-v8a/libmain.so" "$TMP/x/lib/arm64-v8a/libffd113.so" 2>&1) || fail "pixel art download: $(echo "$MARK" | head -1)"
NET=$("$AAPT2" dump permissions "$APK" 2>/dev/null | grep -c "name='android.permission.INTERNET'")
[ $WORKER = 1 ] && case "$MARK" in "pack-download: on "*) fail "--worker-build, but this package has the pixel art download: check it without the flag" ;; esac
case "$MARK" in
  "pack-download: off") [ "$NET" = 0 ] || fail "asks for the internet, but has no download" ;;
  "pack-download: on "*) [ "$NET" = 1 ] || fail "has the download, but no internet permission" ;;
esac
grep -q 'android:usesCleartextTraffic([^)]*)=false' <<<"$MAN" || fail "android:usesCleartextTraffic is not false"
grep -q 'android:networkSecurityConfig' <<<"$MAN" && fail "has a network security file (its own certificate rules)"
NOTES+=("both libraries: $VERS")
NOTES+=("$MARK, internet permission: $([ "$NET" = 0 ] && echo no || echo yes)")
if [ -f "$TMP/x/assets/THIRD-PARTY.txt" ]; then
  for w in dynarmic mcl oaknut Boost; do grep -q "$w" "$TMP/x/assets/THIRD-PARTY.txt" || fail "assets/THIRD-PARTY.txt does not name $w (the 1.1.3 engine's notices)"; done
fi
echo "$LIST" | grep -qiE '(^|/)libjniproxy\.so$|\.obb$|(^|/)(base|split_[^/]*)\.apk$' && fail "contains a game file by name: $(echo "$LIST" | grep -iE '(^|/)libjniproxy\.so$|\.obb$|(^|/)(base|split_[^/]*)\.apk$' | head -3 | tr '\n' ' ')"
HASHES=$(cat "$ROOT"/config/ffd-*.sha256 2>/dev/null | awk '{print $1}' | sort -u)
if [ -n "$HASHES" ]; then
  HIT=$(cd "$TMP/x" && find . -type f -size +1k -exec shasum -a 256 {} + | awk '{print $1, $2}' | while read h f; do echo "$HASHES" | grep -qx "$h" && echo "$f"; done)
  [ -n "$HIT" ] && fail "contains game file(s) by import hash: $(echo $HIT)"
else
  NOTES+=("no config/ffd-*.sha256 found: hash check skipped")
fi
for so in $(echo "$LIST" | grep '\.so$'); do
  # The language packs (src/runtime/lang_*.c: one NUL-terminated block that starts "# ffd-langpack ") are the translators' text, not
  # build paths: cut them out before the search, so "Vata:\n" style text can't trip the strict drive-letter pattern (Fable S4 12-13).
  # The ELF symbol hash tables (.hash / .gnu.hash, found by name AND type in the section headers) are binary hash words, never text:
  # zero them first (same length), so hash bytes that happen to read "c:\K" can't trip it either (v0.5.0 RC 12-15). The same for the
  # machine code (.text / .plt, by name, type AND the executable flag): "mov w1, #24" + "bl" read as "R:\" and a tab and stopped the
  # release build of 0.9.6 (12-30); texts are in .rodata, and pathcheck.py below still reads every raw byte. Only those four
  # sections; the pattern stays as strict. A section header that does not parse stops python -> no strings -> FAIL below (fail closed).
  S=$(python3 -c 'import sys,struct
d=bytearray(open(sys.argv[1],"rb").read())
if d[:4]==b"\x7fELF" and d[4] in (1,2) and d[5]==1:
    w=d[4]==2
    shoff,=struct.unpack_from("<Q" if w else "<I",d,0x28 if w else 0x20)
    shentsize,shnum,shstrndx=struct.unpack_from("<HHH",d,0x3a if w else 0x2e)
    hdr=[struct.unpack_from("<IIQQQQ" if w else "<IIIIII",d,shoff+k*shentsize)[:6] for k in range(shnum)]
    sto=hdr[shstrndx][4]
    for nm,typ,fl,ad,off,size in hdr:
        n=bytes(d[sto+nm:d.index(b"\0",sto+nm)])
        if (n,typ) in ((b".hash",5),(b".gnu.hash",0x6ffffff6)) or (n,typ,fl&4) in ((b".text",1,4),(b".plt",1,4)):
            if off+size>len(d): raise SystemExit("section past the end of file")
            d[off:off+size]=bytes(size)
d=bytes(d)
i=d.find(b"# ffd-langpack ")
while i>=0:
    e=d.find(b"\0",i); e=len(d) if e<0 else e
    d=d[:i]+d[e:]; i=d.find(b"# ffd-langpack ")
sys.stdout.buffer.write(d)' "$TMP/x/$so" | strings -a)
  [ -n "$S" ] || { fail "$so: could not read its strings (python3 / strings failed)"; continue; }  # fail closed (Fable R2 12-13)
  grep -qE 'ffd-cov\.txt|gen-cov' <<<"$S" && fail "$so is a coverage build (cov / gen-cov markers)"
  P=$(echo "$S" | grep -E '/Users/|/home/[A-Za-z0-9_.-]+/|(^|[^A-Za-z0-9])[A-Za-z]:\\|/private/tmp/|/private/var/folders/|/var/folders/' | grep -v '^/home/runner/work/\|[^A-Za-z]/home/runner/work/' | sort -u)
  [ -n "$P" ] && fail "$so has build-machine path(s): $(echo "$P" | head -2 | tr '\n' ' ')($(echo "$P" | wc -l | tr -d ' ') distinct)"
  CI=$(echo "$S" | grep -o '/home/runner/work/[^/]*' | sort -u | sed 's|/home/runner/work/||' | tr '\n' ' ')
  [ -n "$CI" ] && NOTES+=("$so: third-party CI paths of prebuilt $CI(allowed)")
done

# Fable 4.4: every file of the APK (dex, arsc, binary XML, assets, META-INF, the .so too), raw bytes as ASCII and UTF-16LE, the personal
# words read at run time (tools/pathcheck.py prints a hit on one as "<personal word>")
if command -v python3 >/dev/null; then
  PC=$(python3 "$ROOT/tools/pathcheck.py" "$APK" 2>&1); PCRC=$?
  if [ $PCRC -ne 0 ]; then fail "pathcheck: $(echo "$PC" | sed -n '2,4p' | sed 's/^ *//' | tr '\n' ' ')($(echo "$PC" | head -1 | sed 's/^pathcheck: //'))"
  else NOTES+=("$(echo "$PC" | tail -1)"); fi
else
  fail "python3 not found: tools/pathcheck.py (paths and personal names in every file) did not run"
fi

# the switch that makes Android ask before an update (ReopenActivity, files/test-ask) is for test builds only
for d in $(cd "$TMP/x" 2>/dev/null && ls classes*.dex); do LC_ALL=C grep -aqF 'test-ask' "$TMP/x/$d" && fail "$d: the test switch test-ask is in it"; done
[ -f "$TMP/x/classes.dex" ] || fail "classes.dex is not there: not looked for the test switch"

for n in ${NOTES[@]+"${NOTES[@]}"}; do echo "note: $n"; done
if [ $FAILS -gt 0 ]; then echo "check-release-apk: $FAILS problem(s) in $(basename "$APK")"; exit 1; fi
SCHEMES=$(echo "$SIG" | sed -n 's/^Verified using \(v[0-9]\) scheme.*: true/\1/p' | tr '\n' ' ')
if [ $WORKER = 1 ]; then
  SG="not signed"; [ -z "$GOT" ] || SG="signed ${SCHEMES}cert $GOT"
  echo "PASS (worker build, not for players) $(basename "$APK"): $ID $VN ($VC), $SG, $(echo "$LIST" | grep -c '\.so$') libs, $(du -k "$APK" | cut -f1) KiB"
  exit 0
fi
echo "PASS $(basename "$APK"): $ID $VN ($VC), signed ${SCHEMES}cert $GOT, $(echo "$LIST" | grep -c '\.so$') libs, $(du -k "$APK" | cut -f1) KiB"
