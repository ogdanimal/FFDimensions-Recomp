#!/usr/bin/env bash
# verify-download.sh FILE NAME: FILE's SHA-256 must equal NAME's line in config/deps.sha256 (Fable CI review C.4).
# On a mismatch (or no line for NAME) the file is deleted and the script fails, so nothing unverified is unpacked or used.
# sha256sum (Linux, Git Bash) or shasum -a 256 (macOS).
set -euo pipefail
f=$1 name=$2
list="$(cd "$(dirname "$0")/.." && pwd)/config/deps.sha256"
want=$(awk -v n="$name" '$2 == n {print $1}' "$list")
[ ${#want} = 64 ] || { echo "verify-download: no SHA-256 for '$name' in config/deps.sha256" >&2; rm -f "$f"; exit 1; }
if command -v sha256sum > /dev/null; then got=$(sha256sum "$f" | cut -d' ' -f1); else got=$(shasum -a 256 "$f" | cut -d' ' -f1); fi
[ "$got" = "$want" ] || { echo "verify-download: $name: SHA-256 $got, expected $want: deleted" >&2; rm -f "$f"; exit 1; }
