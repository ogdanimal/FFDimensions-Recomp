#!/bin/bash
# The owner enters the Actions secrets of FFDimensions-Recomp (adapted from the Skies of Arcadia recomp's script; run by the owner,
# never by an agent: the values are typed into hidden prompts, never printed, never written to disk):
#   FFD_SECRETS_REPO_WITH_PAT  the secrets repo's clone URL with a fine-grained, read-only, expiring token
#   FFD_ARTIFACT_KEY           a fresh random key (encrypts the codegen artifact between jobs; nobody needs to know it)
#   RELEASE_*                  the Android release key (FFD_KEYSTORE=<the keystore>, alias ffdrecomp), when present
# Each value is proven before it is stored (the token clones the secrets repo and reads the game library with the pinned hash; the
# keystore password opens the keystore and its certificate is the recorded one); a failure changes nothing.
#   tools/set-release-secrets.sh [--environments] OWNER/REPO OWNER/SECRETS_REPO
#   e.g. tools/set-release-secrets.sh --environments <owner>/FFDimensions-Recomp <owner>/<private secrets repo>
# --environments (once tools/setup-github-protection.sh has made them): FFD_* go into the environment ci (the build jobs), RELEASE_*
# into release (android-sign alone), and the repo-level copies are deleted.
set -u
cd "$(dirname "$0")/.."
ENVS=
[ "${1:-}" = --environments ] && { ENVS=1; shift; }
REPO=${1:?usage: tools/set-release-secrets.sh [--environments] OWNER/REPO OWNER/SECRETS_REPO}
SECRETS_REPO=${2:?usage: tools/set-release-secrets.sh [--environments] OWNER/REPO OWNER/SECRETS_REPO}
SO_SHA256=$(awk '$2 == "lib/arm64-v8a/libjniproxy.so" {print $1}' config/ffd-1.2.0-extracted.sha256)
KS=${FFD_KEYSTORE:-release.jks}
ALIAS=${FFD_KEY_ALIAS:-ffdrecomp}
DIGEST=$(sed -n 's/^DIGEST=//p' tools/android/sign-release-apk.sh)   # the recorded release certificate (public)
[ ${#SO_SHA256} = 64 ] && [ -n "$DIGEST" ] || { echo "can't read the pinned hash / digest from config/ and tools/android/"; exit 1; }

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

# --- 1. Secrets-repo token ---------------------------------------------------------------------------------------------------------
printf 'Token that can READ %s (hidden), then Enter: ' "$SECRETS_REPO"
IFS= read -rs TOKEN; echo
TOKEN="${TOKEN//[[:space:]]/}"
[ -n "$TOKEN" ] || { echo "No token entered -- nothing changed."; exit 1; }
URL="https://x-access-token:${TOKEN}@github.com/${SECRETS_REPO}.git"
AUTH=$(printf 'x-access-token:%s' "$TOKEN" | base64 -w0)   # as CI does: an HTTP header through the environment
unset TOKEN
echo "Testing: cloning the secrets repo with this token, as CI does..."
if ! GIT_TERMINAL_PROMPT=0 GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=http.https://github.com/.extraheader \
    GIT_CONFIG_VALUE_0="AUTHORIZATION: basic $AUTH" \
    git clone -q --depth 1 "https://github.com/${SECRETS_REPO}.git" "$TMP/s" 2>"$TMP/err"; then
    sed -E 's#//[^@]*@#//***@#g' "$TMP/err"
    echo "FAILED -- nothing was changed. 'Repository not found' means the token's repository access doesn't include $SECRETS_REPO."
    exit 1
fi
echo "$SO_SHA256  $TMP/s/lib/arm64-v8a/libjniproxy.so" | sha256sum -c --quiet - 2>/dev/null ||
    { echo "The clone worked, but lib/arm64-v8a/libjniproxy.so is missing or isn't the 1.2.0 library -- nothing changed."; exit 1; }
rm -rf "$TMP/s"
echo "OK: the token reads the game library (hash matches)."

# --- 2. Release key (optional without --environments) ------------------------------------------------------------------------------
STOREPASS=
if [ -f "$KS" ]; then
    printf 'Release keystore password for %s (hidden), then Enter: ' "$KS"
    IFS= read -rs STOREPASS; echo
    export STOREPASS
    CERT=$(keytool -list -keystore "$KS" -storepass:env STOREPASS -alias "$ALIAS" -v 2>/dev/null | sed -n 's/^\s*SHA256: //p')
    [ -n "$CERT" ] || { echo "That password doesn't open $KS (alias $ALIAS) -- nothing changed."; exit 1; }
    [ "$CERT" = "$DIGEST" ] || { echo "$KS holds another certificate than the recorded release key -- nothing changed."; exit 1; }
    echo "OK: the keystore opens and holds the recorded release certificate."
elif [ -n "$ENVS" ]; then
    echo "No release key at $KS: the release environment needs it -- nothing changed."
    exit 1
else
    echo "No release key at $KS: skipping the RELEASE_* secrets."
fi

# --- 3. Store ------------------------------------------------------------------------------------------------------------------------
set -e
if [ -n "$ENVS" ]; then
    for e in ci release; do
        gh api "repos/$REPO/environments/$e" >/dev/null 2>&1 ||
            { echo "No environment $e on $REPO: run tools/setup-github-protection.sh first -- nothing changed."; exit 1; }
    done
    FFD_ENVS=(--env ci) RELEASE_ENVS=(--env release)
else
    FFD_ENVS=("") RELEASE_ENVS=("")
fi
put() {  # put NAME, the value on stdin, once per target (the repo, or each environment)
    local name=$1; shift; local value; value=$(cat)
    if [ "$1" = "" ]; then printf '%s' "$value" | gh secret set "$name" --repo "$REPO"; return; fi
    while [ $# -gt 0 ]; do printf '%s' "$value" | gh secret set "$name" --repo "$REPO" "$1" "$2"; shift 2; done
}
printf '%s' "$URL" | put FFD_SECRETS_REPO_WITH_PAT "${FFD_ENVS[@]}"
unset URL AUTH
openssl rand -base64 48 | tr -d '\n' | put FFD_ARTIFACT_KEY "${FFD_ENVS[@]}"
if [ -n "$STOREPASS" ]; then
    base64 -w0 "$KS"          | put RELEASE_KEYSTORE_BASE64 "${RELEASE_ENVS[@]}"
    printf '%s' "$STOREPASS"  | put RELEASE_STORE_PASSWORD  "${RELEASE_ENVS[@]}"
    printf '%s' "$STOREPASS"  | put RELEASE_KEY_PASSWORD    "${RELEASE_ENVS[@]}"
    printf '%s' "$ALIAS"      | put RELEASE_KEY_ALIAS       "${RELEASE_ENVS[@]}"
fi
unset STOREPASS
if [ -n "$ENVS" ]; then
    # Everything is in the environments now; repo-level copies would reach any ref
    for n in FFD_SECRETS_REPO_WITH_PAT FFD_ARTIFACT_KEY RELEASE_KEYSTORE_BASE64 RELEASE_STORE_PASSWORD RELEASE_KEY_PASSWORD \
             RELEASE_KEY_ALIAS; do
        gh secret delete "$n" --repo "$REPO" 2>/dev/null || true
    done
    for e in ci release; do echo "environment $e:"; gh secret list --repo "$REPO" --env "$e"; done
    echo "repo level (should be empty):"
fi
gh secret list --repo "$REPO"
