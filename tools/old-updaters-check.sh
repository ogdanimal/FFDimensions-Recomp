#!/usr/bin/env bash
# Would the versions that players have take this release? They update themselves with THEIR updater, not with this one's.
#   tools/old-updaters-check.sh TAG [FOLDER]     changes nothing. Run it on the signed draft, beside `tools/sign-release.sh check TAG`, before it goes public
# FOLDER: the release's files, when they are here already (the four packages, SHA256SUMS, SHA256SUMS.minisig, NOTES.txt); else they are loaded.
# LIST=FILE: GitHub's list of releases, when it is here already. TAGS_FROM=FOLDER: a checkout that has the public tags (default: this one)
# Every public version from v0.9.6 on, the first with an updater, is taken from its tag: its own list reader, signature check, download and Linux unpacker, built
# as in a release. Each must take all four packages and refuse a changed byte. The unpackers of Windows and macOS need their own systems: tools/win, tools/mac.
# Exit 0 = all of them would take it
set -euo pipefail
cd "$(dirname "$0")/.."
TAG=${1:?usage: tools/old-updaters-check.sh TAG [FOLDER]} HAVE=${2:-} REPO=${REPO:-ogdanimal/FFDimensions-Recomp} HERE=$PWD
[[ $TAG =~ ^v[0-9]+\.[0-9]+\.[0-9]+(\.[0-9]+)?$ ]] || { echo "$TAG is not vMAJOR.MINOR.PATCH[.FIX]"; exit 1; }
V=${TAG#v}; SRC=${TAGS_FROM:-$PWD}
T=$(mktemp -d "${TMPDIR:-/tmp}/oldupd.XXXXXX"); trap 'rm -rf "$T"' EXIT
PACKAGES=("FFDimensions-windows-x64-v%s.zip" "FFDimensions-linux-x64-v%s.tar.gz" "FFDimensions-macos-arm64-v%s.zip" "FFDimensions-android-arm64-v%s.apk")
OLD=$(git -C "$SRC" tag -l 'v[0-9]*' | grep -E '^v[0-9]+(\.[0-9]+){2,3}$' | sort -V | awk -v t="$TAG" '$0 == "v0.9.6" { on = 1 } $0 == t { exit } on')
[ -n "$OLD" ] || { echo "FAIL $SRC has no tag from v0.9.6 on below $TAG: git fetch --tags"; exit 1; }
if [ -n "$HAVE" ]; then mkdir "$T/f"; for f in "$HAVE"/*; do ln -s "$(realpath "$f")" "$T/f/"; done; else mkdir "$T/f"; gh release download "$TAG" --repo "$REPO" --dir "$T/f"; fi
if [ -n "${LIST:-}" ]; then cp "$LIST" "$T/f/list.json"; else gh api "repos/$REPO/releases?per_page=20" > "$T/f/list.json"; fi
# GitHub's list says "draft": true about a draft, and the game never takes one. In our copy it says false, as it will once the release is public
python3 -I - "$T/f/list.json" "$TAG" <<'P'
import json, re, sys
p, tag = sys.argv[1:3]
t = open(p, encoding='utf-8').read(); hit = [r for r in json.loads(t) if r['tag_name'] == tag]
if len(hit) != 1: sys.exit('FAIL GitHub\'s list has %d releases %s' % (len(hit), tag))
if hit[0]['draft']:
    new, n = re.subn(r'("tag_name":\s*"%s"(?:(?!"tag_name").)*?"draft":\s*)true' % re.escape(tag), r'\1false', t, count=1, flags=re.S)
    if n != 1 or [r for r in json.loads(new) if r['tag_name'] == tag and not r['draft']] == []: sys.exit('FAIL the list looks different from what this script knows')
    open(p, 'w', encoding='utf-8').write(new); print('NOTE %s is a draft: in this script\'s copy of the list it says "draft": false' % tag)
else: print('%s is public already: the list is used as it came' % tag)
P
printf '#define FFD_TEST_HOOKS 0\n' > "$T/ffd_testhooks.h"; printf '#define FFD_PACK_ON 1\n#define FFD_PACK_SIZE 0\n' > "$T/ffd_packsrc.h"  # as in a release: no test key, no test server
bad=0
for o in $OLD; do
    S=$T/$o; mkdir "$S"; git -C "$SRC" archive "$o" src | tar -x -C "$S"; H=$S/src/host M=$S/src/third_party/monocypher
    cp "$HERE/tools/ci/old-updater.c" "$H/old-updater.c"
    for p in "${PACKAGES[@]}"; do
        x=() out=(); case $p in *linux*) x=(-DUNPACK "$H/update_tar.c" "$H/update_name.c"); out=("$S/unpacked");; esac
        "${CC:-cc}" -std=gnu11 -O1 -I"$T" -I"$H" -I"$S/src/runtime" -DPACKAGE="\"$p\"" -o "$S/look" "$H/old-updater.c" "$H"/{update_job,update_list,update_ver,update_sig,net_get}.c "$S/src/runtime/sha256.c" "$M/monocypher.c" "$M/monocypher-ed25519.c" "${x[@]}" -lm || { echo "FAIL $o doesn't build"; exit 1; }
        "$S/look" "$T/f" "$V" "${o#v}" "${out[@]}" || bad=1
        if [ ${#out[@]} = 1 ]; then  # what the old unpacker made is what the package's own list says, and what tar makes of it
            mkdir "$S/tar"; tar -xzf "$T/f/$(printf "$p" "$V")" -C "$S/tar" --strip-components=1 || { echo "FAIL tar can't read the package"; bad=1; continue; }
            if diff -r "$S/tar" "$S/unpacked" && [ "$(cd "$S/unpacked" && find . -type f | sed 's,^\./,,' | LC_ALL=C sort)" = "$(LC_ALL=C sort "$S/unpacked/files.txt")" ] && [ -x "$S/unpacked/ffd" ]; then echo "ok   what it unpacked is the package, file by file"; else echo "FAIL what it unpacked is not the package"; bad=1; fi
        fi
    done
done
echo "read by: $(echo $OLD)"
[ $bad = 0 ] && echo "ok   every one of them would take $TAG" || { echo "FAIL an old version would not take $TAG as it should"; exit 1; }
