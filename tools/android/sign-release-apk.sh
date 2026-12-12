#!/bin/bash
# sign-release-apk.sh (owner 12-11): sign the UNSIGNED release APK with the owner's release key, then run the release gate.
# Run by the OWNER in their own terminal (apksigner asks for the keystore password; it is never stored or printed).
# usage: tools/android/sign-release-apk.sh UNSIGNED.apk [OUT.apk]
#   key:  FFD_KEYSTORE (the release keystore, kept outside the repo), alias ffdrecomp (FFD_KEY_ALIAS overrides)
#   tools: the newest ~/Android/Sdk/build-tools/<v>/, else $ANDROID_HOME/build-tools/<v>/ (FFD_BUILD_TOOLS overrides)
#   CI (validate.yml android-sign, M 12-12): FFD_KEYSTORE_PASSWORD (and FFD_KEY_PASSWORD, default the same) in the environment are passed to
#   apksigner as env: references, so nothing is asked and no password is in a process's arguments
# Steps: zipalign check (aligns a copy if needed), apksigner sign (v2 + v3, no v1), apksigner verify, check-release-apk.sh with the
# release certificate's SHA-256 (docs/orch/RELEASE-RC3.md "Release key").
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
IN=${1:-}; [ -n "$IN" ] && [ -f "$IN" ] || { echo "usage: $0 UNSIGNED.apk [OUT.apk]" >&2; exit 2; }
if [ -n "${2:-}" ]; then OUT=$2; elif [ "${IN%-unsigned.apk}" != "$IN" ]; then OUT=${IN%-unsigned.apk}.apk; else OUT=${IN%.apk}-signed.apk; fi
KS=${FFD_KEYSTORE:-release.jks}; ALIAS=${FFD_KEY_ALIAS:-ffdrecomp}
DIGEST=91:6F:8D:79:B8:79:A4:66:BC:5C:9F:E9:A8:FB:51:01:BF:DF:65:46:F2:D3:D7:0D:22:AD:87:3C:7F:1D:94:88
BT=${FFD_BUILD_TOOLS:-$(ls -d "$HOME"/Android/Sdk/build-tools/*/ 2>/dev/null | sort -V | tail -1)}
[ -n "$BT" ] || BT=$(ls -d "${ANDROID_HOME:-/nonexistent}"/build-tools/*/ 2>/dev/null | sort -V | tail -1); BT=${BT%/}
[ -x "$BT/apksigner" ] && [ -x "$BT/zipalign" ] || { echo "apksigner / zipalign not found in $BT" >&2; exit 2; }
[ -f "$KS" ] || { echo "keystore not found: $KS" >&2; exit 2; }
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
SRC=$IN
if ! "$BT/zipalign" -c -p 4 "$IN" >/dev/null 2>&1; then
    echo "zipalign: aligning a copy"; "$BT/zipalign" -p -f 4 "$IN" "$TMP/aligned.apk"; SRC=$TMP/aligned.apk
fi
PASS=()
if [ -n "${FFD_KEYSTORE_PASSWORD:-}" ]; then
    export FFD_KEY_PASSWORD=${FFD_KEY_PASSWORD:-$FFD_KEYSTORE_PASSWORD}
    PASS=(--ks-pass env:FFD_KEYSTORE_PASSWORD --key-pass env:FFD_KEY_PASSWORD)
    echo "Signing $IN -> $OUT with $KS (alias $ALIAS)."
else
    echo "Signing $IN -> $OUT with $KS (alias $ALIAS). Enter the keystore password when asked."
fi
"$BT/apksigner" sign --ks "$KS" --ks-key-alias "$ALIAS" ${PASS[@]+"${PASS[@]}"} --v1-signing-enabled false --v2-signing-enabled true --v3-signing-enabled true \
    --out "$OUT" "$SRC"
"$BT/apksigner" verify --verbose "$OUT" | grep -E '^Verifies|v2|v3' || true
FFD_BUILD_TOOLS=$BT "$ROOT/tools/android/check-release-apk.sh" "$OUT" "$DIGEST"
sha256sum "$OUT"
