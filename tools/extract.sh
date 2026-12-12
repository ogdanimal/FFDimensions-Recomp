#!/usr/bin/env bash
# Verify the five Play splits of FFD 1.2.0 against config/ffd-1.2.0.sha256, then extract the
# engine library and data file into orig/ and verify those too.
# Usage: tools/extract.sh <dir holding base.apk, split_asset_pack.apk, split_config.*.apk>
# Pull them from a device with:  adb shell pm path com.square_enix.android_googleplay.ffl_gp
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
src=${1:?usage: tools/extract.sh <apk dir>}
src=$(cd "$src" && pwd)
# macOS has no sha256sum; shasum -a 256 reads the same files
command -v sha256sum >/dev/null || sha256sum() { shasum -a 256 "$@"; }

echo "== APK splits"
(cd "$src" && sha256sum -c "$root/config/ffd-1.2.0.sha256")

echo "== extracting"
unzip -oq "$src/split_config.arm64_v8a.apk" lib/arm64-v8a/libjniproxy.so -d "$root/orig"
unzip -oq "$src/split_asset_pack.apk" assets/main.obb -d "$root/orig"
mkdir -p "$root/orig/raw"
unzip -oqj "$src/base.apk" 'res/raw/*' -d "$root/orig/raw"
(cd "$root/orig" && sha256sum -c "$root/config/ffd-1.2.0-extracted.sha256")
echo "OK: orig/lib/arm64-v8a/libjniproxy.so, orig/assets/main.obb, orig/raw/ (res/raw)"
