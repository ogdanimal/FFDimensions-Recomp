#!/usr/bin/env bash
# Cut a release from a commit that validate passed on (adapted from the Skies of Arcadia recomp's tools/release.sh): bring main to
# it (fast-forward from dev when it isn't on main yet), tag it (which starts .github/workflows/release.yml), and wait for the DRAFT
# release. The owner publishes the draft by hand after the packages are downloaded and tested (owner 12-12).
#   tools/release.sh VERSION SHA        e.g. tools/release.sh 0.1.0 1a2b3c4
# The release text is release-notes/vVERSION.md, committed at SHA (release.yml reads it at the tag and refuses without it); release-notes/vVERSION.short.txt = the
# few lines the game shows (tools/ci/short-notes.py).
set -euo pipefail
cd "$(dirname "$0")/.."
USAGE="usage: tools/release.sh VERSION SHA"
VERSION=${1:?$USAGE}
SHA=$(git rev-parse --verify "${2:?$USAGE}^{commit}")
TAG=v$VERSION
REPO=$(gh repo view --json nameWithOwner --jq .nameWithOwner)
[[ $TAG =~ ^v[0-9]+\.[0-9]+\.[0-9]+(\.[0-9]+)?(-[0-9A-Za-z.]+)?$ ]] || { echo "$TAG is not vMAJOR.MINOR.PATCH[.FIX][-suffix]"; exit 1; }  # .FIX: a quick fix release (0.9.2.1)
git cat-file -e "$SHA:release-notes/$TAG.md" 2>/dev/null || { echo "release-notes/$TAG.md is not committed at $SHA -- stopping."; exit 1; }
git cat-file -e "$SHA:release-notes/$TAG.short.txt" 2>/dev/null || { echo "release-notes/$TAG.short.txt (the few lines the game shows) is not committed at $SHA -- stopping."; exit 1; }

git fetch -q origin
git ls-remote --exit-code origin "refs/tags/$TAG" >/dev/null && { echo "$TAG already exists -- stopping."; exit 1; }
GREEN=$(gh run list --repo "$REPO" --workflow validate.yml --commit "$SHA" --json conclusion \
        --jq '[.[] | select(.conclusion == "success")] | length')
[ "$GREEN" -gt 0 ] || { echo "no green validate run for $SHA -- stopping."; exit 1; }

if git merge-base --is-ancestor "$SHA" origin/main; then
    echo "1/3 $SHA is on main"
elif git rev-parse -q --verify origin/dev > /dev/null && git merge-base --is-ancestor "$SHA" origin/dev &&
     git merge-base --is-ancestor origin/main "$SHA"; then
    echo "1/3 fast-forwarding main to $SHA"
    git push origin "$SHA:refs/heads/main"
else
    echo "$SHA is neither on main nor a dev commit main can fast-forward to -- stopping."; exit 1
fi
echo "2/3 tagging $TAG (starts release.yml)"
git tag "$TAG" "$SHA"
git push origin "$TAG"

# A private repo has recorded pushes without starting workflows (the Skies recomp, 2026-10-13). Wait up to 5 minutes for the tag's
# release run (by tag name or by commit). If none shows up, STOP and print the command: this script never starts one itself, so a
# late-appearing run can never be doubled (Fable CI review nit).
release_runs() {
    { gh run list --repo "$REPO" --workflow release.yml --branch "$TAG" --json databaseId --jq '.[].databaseId'
      gh run list --repo "$REPO" --workflow release.yml --commit "$SHA" --json databaseId --jq '.[].databaseId'; } 2>/dev/null | grep -c .
}
for _ in $(seq 15); do [ "$(release_runs)" -gt 0 ] && break; sleep 20; done
if [ "$(release_runs)" -eq 0 ]; then
    echo "   no release run for $TAG after 5 minutes. Check the repository's Actions page; if there is really none, start it once:"
    echo "     gh workflow run release.yml --repo $REPO --ref $TAG"
    echo "   then wait for the draft release ($0 is done here)."
    exit 1
fi

echo "3/3 waiting for the draft release (checks every minute; the android-sign job waits for the owner's approval)"
until gh release view "$TAG" --repo "$REPO" >/dev/null 2>&1; do sleep 60; printf .; done; echo
gh release view "$TAG" --repo "$REPO" --json url,isDraft,assets --jq '.url, "draft: \(.isDraft)", (.assets[] | "  \(.name)")'
echo "Done: download and test every package, then publish the draft."
