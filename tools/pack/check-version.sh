#!/usr/bin/env bash
# check-version.sh PROGRAM... : the version each built program names (src/host/update_ver.c), read from the files themselves. Prints one line, "ffd-version: 0.9.6".
# Fails when a program names none or two, when two of them differ, or when it is not the release's number (set(FFD_RELEASE_VERSION "...") in the root CMakeLists.txt).
# Why: the 1.1.3 engine is built by itself. One that still had the old number got into a test package (12-30): the update came in, but in 1.1.3 it never counted
# as alive, and the old folder stayed. For all four packages: give it every program with our code in it (ffd + libffd113.so, ffd.exe + ffd113.dll, the Mac's ffd,
# libmain.so + libffd113.so). WANT=0.9.7 in front: another number than CMakeLists.txt has (rehearsals)
# On a tag (GITHUB_REF_TYPE=tag, GitHub's release workflow) the tag, the number in CMakeLists.txt and the programs must be one version, and each program must say that it
# is a release ("ffd-build: release"): one that takes itself for an own build never looks for updates, and no update could repair that
set -euo pipefail
export LC_ALL=C
R=$(cd "$(dirname "$0")/../.." && pwd)
[ $# -gt 0 ] || { echo "usage: check-version.sh PROGRAM..." >&2; exit 2; }
want=${WANT:-$(sed -nE 's/^ *set\(FFD_RELEASE_VERSION "([0-9.]+)"\).*/\1/p' "$R/CMakeLists.txt" | head -1)}
[ -n "$want" ] || { echo "no line set(FFD_RELEASE_VERSION \"x.y.z\") in CMakeLists.txt" >&2; exit 1; }
kind=
if [ "${GITHUB_REF_TYPE:-}" = tag ]; then
    [ "${GITHUB_REF_NAME:-}" = "v$want" ] || { echo "the tag is ${GITHUB_REF_NAME:-not known}, CMakeLists.txt or WANT says $want" >&2; exit 1; }
    kind=release
fi
for f in "$@"; do
    [ -f "$f" ] || { echo "check-version.sh: no $f" >&2; exit 1; }
    got=$(grep -aoE 'ffd-version: ([0-9]+(\.[0-9]+)+|dev)' "$f" | sort -u | paste -sd'|' - || true)
    [ "$got" = "ffd-version: $want" ] || { echo "$(basename "$f") names \"${got:-no version}\", this package is for $want: build it again from the start" >&2; exit 1; }
    is=$(grep -aoE 'ffd-build: (release|own)' "$f" | sort -u | paste -sd'|' - || true)
    [ -z "$kind" ] || [ "$is" = "ffd-build: $kind" ] || { echo "$(basename "$f") says \"${is:-nothing}\" on a tag: as it is, it would never look for an update" >&2; exit 1; }
done
echo "ffd-version: $want"
