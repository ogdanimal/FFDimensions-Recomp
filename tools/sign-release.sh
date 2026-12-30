#!/usr/bin/env bash
# The signature the game's updater asks for (src/host/update_sig.c). Two uses:
#   tools/sign-release.sh check TAG         is this release whole, and would the game take it? Changes nothing. Run it right before the draft goes public
#   tools/sign-release.sh sign TAG KEYFILE  the owner, on their own PC: check all files, sign SHA256SUMS (minisign asks for the password), upload the .minisig
# Without a signature that fits, the game only shows the release's page and offers no update.
# Beside check, on the signed draft: tools/old-updaters-check.sh TAG (would the versions that players have take it?).
# Before a new key: check the release with the verifier of the last public version, too. It only knows the keys it was built with; that script does it.
# The secret key is never in this repository, on GitHub or on a build machine. KEYFILE is only handed to minisign.
# TESTED=FOLDER in front: the packages that were tested; they must be the very same files. sign needs it (UNTESTED=1 instead: you know that nobody compared them).
# The source here must be the tag's: the keys and the check are taken from it.
# Exit 0 = the game would take it. 1 = something is wrong, 3 = whole, but not signed.
set -euo pipefail
cd "$(dirname "$0")/.."
USAGE="usage: tools/sign-release.sh check TAG | sign TAG KEYFILE"
WHAT=${1:?$USAGE} TAG=${2:?$USAGE} KEY=${3:-}
case $WHAT in check) ;; sign) [ -f "$KEY" ] || { echo "$USAGE"; exit 1; };; *) echo "$USAGE"; exit 1;; esac
[[ $TAG =~ ^v[0-9]+\.[0-9]+\.[0-9]+(\.[0-9]+)?$ ]] || { echo "$TAG is not vMAJOR.MINOR.PATCH[.FIX]"; exit 1; }
if [ "$WHAT" = sign ]; then command -v minisign > /dev/null || { echo "minisign is not installed"; exit 1; }; fi
if [ "$WHAT" = sign ] && [ -z "${TESTED:-}" ] && [ "${UNTESTED:-}" != 1 ]; then echo "FAIL which files were tested? TESTED=FOLDER in front (or UNTESTED=1)"; exit 1; fi
REPO=${REPO:-ogdanimal/FFDimensions-Recomp}
PACKAGES=("FFDimensions-windows-x64-$TAG.zip" "FFDimensions-linux-x64-$TAG.tar.gz" "FFDimensions-macos-arm64-$TAG.zip" "FFDimensions-android-arm64-$TAG.apk")
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
no() { echo "FAIL $*"; exit 1; }

HERE=$(git rev-parse HEAD) || no "this is no checkout of the source"
THERE=$(gh api "repos/$REPO/commits/$TAG" --jq .sha) || no "GitHub has no tag $TAG"
[ "$HERE" = "$THERE" ] || no "the source here is $HERE, the tag $TAG is $THERE: check out the tag first"
[ -z "$(git status --porcelain -- src tools)" ] || no "the source here has been changed: git status"
gh release view "$TAG" --repo "$REPO" --json tagName,assets --jq '.tagName, (.assets[] | "\(.size) \(.name)")' > "$T/there" || no "no release $TAG"
[ "$(head -1 "$T/there")" = "$TAG" ] || no "GitHub answered with another release"
mkdir "$T/f"
gh release download "$TAG" --repo "$REPO" --dir "$T/f"
cd "$T/f"
[ -s SHA256SUMS ] || no "no SHA256SUMS"
[ -s NOTES.txt ] || no "no NOTES.txt (the few lines the game shows)"
[ "$(stat -c %s NOTES.txt)" -le 4096 ] || no "NOTES.txt has over 4 KB: the game would not show it"
for p in "${PACKAGES[@]}"; do [ -s "$p" ] || no "no $p"; done

# the list names every file once, and every file is the one it names. Nothing else lies in the release
grep -qvE '^[0-9a-f]{64} [ *][A-Za-z0-9._-]+$' SHA256SUMS && no "SHA256SUMS has a line that is no checksum"
sed 's/^.\{66\}//' SHA256SUMS | LC_ALL=C sort > "$T/named"
find . -type f ! -name SHA256SUMS ! -name SHA256SUMS.minisig | sed 's,^\./,,' | LC_ALL=C sort > "$T/have"
cmp -s "$T/named" "$T/have" || { diff "$T/named" "$T/have" || true; no "SHA256SUMS does not name exactly the release's files"; }
sha256sum -c --quiet --strict SHA256SUMS || no "a file is not the one SHA256SUMS names"
echo "ok   SHA256SUMS names all $(wc -l < SHA256SUMS) files, and they are right"

# every program in the packages is this version and the build of a release: one that takes itself for an own build would never look for an update again
python3 -I - "${PACKAGES[@]}" <<'P' || no "a package could not be read"
import os, sys, tarfile, zipfile
want = {'.zipw': ('ffd.exe', 'ffd113.dll'), '.gz': ('ffd', 'libffd113.so'), '.zipm': ('ffd',), '.apk': ('libmain.so', 'libffd113.so')}
for p in sys.argv[1:]:
    kind = '.zipw' if 'windows' in p else '.zipm' if 'macos' in p else os.path.splitext(p)[1]
    if kind == '.gz':
        t = tarfile.open(p); files = {m.name: (lambda m=m: t.extractfile(m).read()) for m in t if m.isfile()}
    else:
        z = zipfile.ZipFile(p); files = {n: (lambda n=n: z.read(n)) for n in z.namelist() if not n.endswith('/')}
    for name in want[kind]:
        hit = [n for n in files if n.split('/')[-1] == name]
        if len(hit) != 1: sys.exit('%s: %d files are called %s, not one' % (p, len(hit), name))
        os.makedirs('../in', exist_ok=True); open('../in/%s.%s' % (kind[1:], name), 'wb').write(files[hit[0]]())  # (our own name: nothing of the package's paths)
P
cd - > /dev/null
GITHUB_REF_TYPE=tag GITHUB_REF_NAME=$TAG tools/pack/check-version.sh "$T"/in/* || no "a program in the packages is not the release $TAG"
cd "$T/f"
echo "ok   all $(ls "$T/in" | wc -l) programs in the packages are $TAG, each the build of a release"
if [ -n "${TESTED:-}" ]; then
    for p in "${PACKAGES[@]}"; do cmp -s "$p" "$TESTED/$p" || no "$p is not the file that was tested"; done
    echo "ok   the packages are the ones that were tested"
fi
echo "The notes the game will show:"; sed 's/^/    /' NOTES.txt

cd - > /dev/null
M=src/third_party/monocypher
echo "#define FFD_TEST_HOOKS 0" > "$T/ffd_testhooks.h"  # as in a release: only the keys in the source count
"${CC:-cc}" -O1 -I"$T" -o "$T/sig-file" tools/ci/sig-file.c src/host/update_sig.c $M/monocypher.c $M/monocypher-ed25519.c || no "the check does not compile"
fits() { local r=0; "$T/sig-file" "$T/f/SHA256SUMS" "$1" || r=$?; [ $r != 3 ] || no "this source has no public key yet (src/host/update_sig.c)"; return $r; }
if [ -s "$T/f/SHA256SUMS.minisig" ]; then
    if fits "$T/f/SHA256SUMS.minisig"; then echo "ok   signed, and the game takes the signature"; exit 0; fi
    echo "FAIL there is a signature, but the game would not take it"
    [ "$WHAT" = sign ] || exit 1
elif [ "$WHAT" = check ]; then echo "NOT SIGNED: the game would only show the page"; exit 3; fi

echo; cat "$T/f/SHA256SUMS"; echo
minisign -S -H -s "$KEY" -m "$T/f/SHA256SUMS" -x "$T/new.minisig" -t "FFDimensions-Recomp $TAG"
fits "$T/new.minisig" || no "the game would not take this signature: another key? Nothing was uploaded"
mv "$T/new.minisig" "$T/f/SHA256SUMS.minisig"
gh release upload "$TAG" --repo "$REPO" --clobber "$T/f/SHA256SUMS.minisig"
echo "ok   signed and uploaded. Last look:"
exec "$0" check "$TAG"
