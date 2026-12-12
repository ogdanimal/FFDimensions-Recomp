#!/usr/bin/env bash
# build-module.sh (M, 12-12, docs/orch/RELEASE-PLAN-0.1.0.md 1b): the APK's native libraries WITHOUT Gradle, from the generated C in build/gen,
# for CI's android-module job (it holds the decrypted codegen; Gradle and its downloaded plugins never see it) and for a local check.
# The same CMake configuration the Gradle release build uses (android/app/build.gradle: defaultConfig + buildTypes.release), so
# `./gradlew assembleRecompRelease -PffdPrebuiltLibs=OUT` packages exactly these libraries.
# usage: tools/android/build-module.sh OUT   ->  OUT/arm64-v8a/{libmain.so, libSDL3.so, libffd113.so}
#   NDK    the NDK folder (default: $ANDROID_HOME/ndk/<ndkVersion of build.gradle>, else ~/Android/ndk/<that version>)
#   CMAKE  the cmake binary (default: the SDK's cmake/<version of build.gradle>, else cmake on PATH); Ninja must be on PATH
# Needs: build/gen (make build/gen/funcs.h, or the CI codegen artifact), tools/fetch-deps.sh android, tools/v113/fetch-dynarmic.sh.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${1:?usage: $0 OUT}
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
GRADLE=$ROOT/android/app/build.gradle
NDKV=$(sed -n 's/^ *ndkVersion *= *"\(.*\)".*/\1/p' "$GRADLE" | head -1)
CMAKEV=$(sed -n 's/^ *version *= *"\(.*\)".*/\1/p' "$GRADLE" | head -1)
NDK=${NDK:-}
for d in "${ANDROID_HOME:-/nonexistent}/ndk/$NDKV" "$HOME/Android/ndk/$NDKV" "$HOME/Android/Sdk/ndk/$NDKV"; do [ -n "$NDK" ] || { [ -d "$d" ] && NDK=$d; }; done
[ -n "$NDK" ] && [ -f "$NDK/build/cmake/android.toolchain.cmake" ] || { echo "NDK $NDKV not found (set NDK)" >&2; exit 2; }
CMAKE=${CMAKE:-}
for c in "${ANDROID_HOME:-/nonexistent}/cmake/$CMAKEV/bin/cmake" "$HOME/Android/cmake/$CMAKEV/bin/cmake" "$HOME/Android/Sdk/cmake/$CMAKEV/bin/cmake"; do
    [ -n "$CMAKE" ] || { [ -x "$c" ] && CMAKE=$c; }; done
CMAKE=${CMAKE:-cmake}
[ -f "$ROOT/build/gen/funcs.h" ] || { echo "build/gen/funcs.h missing (make build/gen/funcs.h, or the decrypted CI codegen)" >&2; exit 2; }
[ -f "$ROOT/build/deps-android/dawn/lib/libwebgpu_dawn.a" ] || { echo "build/deps-android missing: tools/fetch-deps.sh android" >&2; exit 2; }
[ -f "$ROOT/build/third_party/dynarmic/CMakeLists.txt" ] || { echo "dynarmic missing (the 1.1.3 engine): tools/v113/fetch-dynarmic.sh" >&2; exit 2; }
"$ROOT/tools/mkhashes.sh" "$ROOT/build/gen"  # import_hashes.h: from config/ only (CMake does not make it when the generator is off)
B=$ROOT/build/android-module
echo "NDK $NDK, $("$CMAKE" --version | head -1), out $OUT"
# AGP's release native build: RelWithDebInfo (the APK packaging strips the debug info), arm64-v8a, android-29, static libc++
"$CMAKE" -S "$ROOT" -B "$B" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" -DANDROID_NDK="$NDK" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_static \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_LIBRARY_OUTPUT_DIRECTORY="$OUT/arm64-v8a" \
    -DFFD_DEPS_DIR="$ROOT/build/deps-android" -DFFD_GEN_DIR="$ROOT/build/gen" -DFFD_TEST_HOOKS=OFF
"$CMAKE" --build "$B" --parallel "${FFD_JOBS:-$(getconf _NPROCESSORS_ONLN)}"
for l in libmain.so libSDL3.so libffd113.so; do [ -f "$OUT/arm64-v8a/$l" ] || { echo "missing $OUT/arm64-v8a/$l" >&2; exit 1; }; done
ls -l "$OUT/arm64-v8a"
