#!/usr/bin/env bash
# Fetch the pinned dynarmic (A32 JIT for the 1.1.3 prototype, src/v113) and the Boost headers it needs into
# build/third_party (ignored by git). Licences: dynarmic 0BSD; linked bundled deps mcl, oaknut, robin-map, fmt, zydis,
# zycore MIT; Boost BSL-1.0 (headers only). Tests (catch, unicorn) are never built.
# Source: Vita3K/dynarmic (upstream merryhime/dynarmic is gone; lioncash/dynarmic archived 2024). ORCH OK 12-09.
# Fallback when a download fails: a local folder with the same tarballs (FFD_THIRD_PARTY_MIRROR), checked by the same sha256.
set -euo pipefail
cd "$(dirname "$0")/../.."

DYN_REPO=https://github.com/Vita3K/dynarmic.git
DYN_COMMIT=e6fc9c5d8e6bad0572fd916a734d144d5048258c
DYN_TARBALL=dynarmic-vita3k-e6fc9c5d8e.tar.gz
DYN_SHA=788c98282d3026557035cf1e63a7d1b5d938c56a300b09176e1ce724be2ac83b
BOOST_URL=https://archives.boost.io/release/1.86.0/source/boost_1_86_0.tar.gz
BOOST_TARBALL=boost_1_86_0.tar.gz
BOOST_SHA=2575e74ffc3ef1cd0babac2c1ee8bdb5782a0ee672b1912da40e5b4b591ca01f
MIRROR=${FFD_THIRD_PARTY_MIRROR:-}
TP=build/third_party
mkdir -p "$TP"

sha_ok() { local s; if command -v sha256sum >/dev/null; then s=$(sha256sum "$1"); else s=$(shasum -a 256 "$1"); fi; [ "${s%% *}" = "$2" ]; }  # Git Bash (CI windows) has no shasum; macOS has no sha256sum

if [ ! -f "$TP/dynarmic/.pinned-$DYN_COMMIT" ]; then
    rm -rf "$TP/dynarmic" "$TP/dynarmic.tmp"
    if git clone -q --filter=blob:none "$DYN_REPO" "$TP/dynarmic.tmp" 2>/dev/null &&
       git -C "$TP/dynarmic.tmp" checkout -q "$DYN_COMMIT" 2>/dev/null &&
       [ "$(git -C "$TP/dynarmic.tmp" rev-parse HEAD)" = "$DYN_COMMIT" ]; then
        mv "$TP/dynarmic.tmp" "$TP/dynarmic"
    else
        echo "== dynarmic: clone failed, using the mirror tarball"
        rm -rf "$TP/dynarmic.tmp"
        sha_ok "$MIRROR/$DYN_TARBALL" "$DYN_SHA" || { echo "mirror $MIRROR/$DYN_TARBALL missing or wrong sha256" >&2; exit 1; }
        mkdir -p "$TP/dynarmic"
        tar xzf "$MIRROR/$DYN_TARBALL" -C "$TP/dynarmic" --strip-components=1
    fi
    touch "$TP/dynarmic/.pinned-$DYN_COMMIT"
fi

if [ ! -d "$TP/boost_1_86_0/boost" ]; then
    if ! { curl -fsSL --retry 3 -o "$TP/$BOOST_TARBALL" "$BOOST_URL" && sha_ok "$TP/$BOOST_TARBALL" "$BOOST_SHA"; }; then
        echo "== boost: download failed, using the mirror tarball"
        sha_ok "$MIRROR/$BOOST_TARBALL" "$BOOST_SHA" || { echo "mirror $MIRROR/$BOOST_TARBALL missing or wrong sha256" >&2; exit 1; }
        cp "$MIRROR/$BOOST_TARBALL" "$TP/$BOOST_TARBALL"
    fi
    tar xzf "$TP/$BOOST_TARBALL" -C "$TP" boost_1_86_0/boost boost_1_86_0/LICENSE_1_0.txt
    rm -f "$TP/$BOOST_TARBALL"
fi
echo "dynarmic $DYN_COMMIT + boost 1.86.0 headers in $TP"
