#!/usr/bin/env bash
# check-marker.sh PROGRAM... : what the built programs say about the pixel art download (src/host/packsrc.c), read from the files themselves.
# Prints one line, "pack-download: off" or "pack-download: on <size> <sha256>". Fails when a program says nothing, when two of them differ, when it
# is not what release/pack-source.txt says, or when a program without the download holds any of its network code. For release packages (test hooks OFF)
# FFD_PACK_WORKER=1 (tools/android/check-release-apk.sh --worker-build): a worker's tree, whose release/pack-source.txt is emptied on purpose while
# src/host/packnews.h still has the words for the real pack: those words are not compared. Only with an emptied address; the programs must say "off".
set -euo pipefail
export LC_ALL=C
R=$(cd "$(dirname "$0")/../.." && pwd); S="$R/release/pack-source.txt"
[ $# -gt 0 ] || { echo "usage: check-marker.sh PROGRAM..." >&2; exit 2; }
val() { sed -n "s/^$1=//p" "$S"; }
want="pack-download: off"; [ -z "$(val sha256)" ] || want="pack-download: on $(val size) $(val sha256)"
# the words of the page "New pixel art" (src/host/packnews.h) are about this pack: a later one never comes up with the old words. "" = no page, on purpose
news=$(sed -n 's/^#define PACK_NEWS_FOR "\([^"]*\)".*/\1/p' "$R/src/host/packnews.h")
if [ "${FFD_PACK_WORKER:-}" = 1 ]; then
    [ -z "$(val sha256)" ] || { echo "FFD_PACK_WORKER: release/pack-source.txt has an address: this is not a worker's tree" >&2; exit 1; }
    news=
fi
[ -z "$news" ] || [ "$news" = "$(val sha256)" ] || { echo "src/host/packnews.h: its words are for the pack $news, release/pack-source.txt has $(val sha256)" >&2; exit 1; }
[ -n "$news" ] || [ -z "$(val sha256)" ] || echo "note: no words for this pack in src/host/packnews.h: the page \"New pixel art\" does not come up" >&2
for f in "$@"; do
    got=$(grep -aoE 'pack-download: (off|on [0-9]+ [0-9a-f]{64})' "$f" | sort -u || true)
    [ "$got" = "$want" ] || { echo "$(basename "$f") says \"${got:-nothing}\", release/pack-source.txt says \"$want\"" >&2; exit 1; }
    if [ "$want" = "pack-download: off" ]; then
        bad=$(grep -aoiE 'winhttp|libcurl|curl_easy|NSURLSession|drive\.(usercontent\.)?google\.com|mediafire\.com' "$f" | sort -u | paste -sd' ' - || true)
        [ -z "$bad" ] || { echo "$(basename "$f") has no download, but holds: $bad" >&2; exit 1; }
    fi
done
echo "$want"
