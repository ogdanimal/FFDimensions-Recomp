#!/usr/bin/env bash
# check-marker.sh PROGRAM... : what the built programs say about the pixel art download (src/host/packsrc.c), read from the files themselves.
# Prints one line, "pack-download: off" or "pack-download: on <size> <sha256>". Fails when a program says nothing, when two of them differ, when it
# is not what release/pack-source.txt says, or when a program without the download holds any of its network code. For release packages (test hooks OFF)
set -euo pipefail
export LC_ALL=C
R=$(cd "$(dirname "$0")/../.." && pwd); S="$R/release/pack-source.txt"
[ $# -gt 0 ] || { echo "usage: check-marker.sh PROGRAM..." >&2; exit 2; }
val() { sed -n "s/^$1=//p" "$S"; }
want="pack-download: off"; [ -z "$(val sha256)" ] || want="pack-download: on $(val size) $(val sha256)"
for f in "$@"; do
    got=$(grep -aoE 'pack-download: (off|on [0-9]+ [0-9a-f]{64})' "$f" | sort -u || true)
    [ "$got" = "$want" ] || { echo "$(basename "$f") says \"${got:-nothing}\", release/pack-source.txt says \"$want\"" >&2; exit 1; }
    if [ "$want" = "pack-download: off" ]; then
        bad=$(grep -aoiE 'winhttp|libcurl|curl_easy|NSURLSession|drive\.(usercontent\.)?google\.com|mediafire\.com' "$f" | sort -u | paste -sd' ' - || true)
        [ -z "$bad" ] || { echo "$(basename "$f") has no download, but holds: $bad" >&2; exit 1; }
    fi
done
echo "$want"
