#!/usr/bin/env bash
# Fetch the renderer/window dependencies into build/deps (ignored by git):
#   Dawn (WebGPU) prebuilt package, the same version the Skies Aurora renderer pins,
#   SDL3 built from source as a static library.
# Usage: tools/fetch-deps.sh            (Linux x86_64/aarch64, macOS arm64)
#        tools/fetch-deps.sh android    (-> build/deps-android: Dawn android-aarch64, SDL3 source, fonts; docs/PLATFORM-ANDROID.md)
#        tools/fetch-deps.sh fonts      (the fonts only, into build/deps/fonts: the Windows build)
set -euo pipefail
cd "$(dirname "$0")/.."

DAWN_VERSION=v20260807.225922   # github.com/encounter/dawn releases (Aurora's AURORA_DAWN_VERSION)
SDL_REF=release-3.4.10          # Aurora's AURORA_SDL3_REF
DEPS=build/deps
mkdir -p "$DEPS"

# Fonts (owner decision 12-07): Noto Sans for Latin text, Noto Sans CJK (region subsets) for
# Japanese, Simplified/Traditional Chinese and Korean. SIL Open Font License; bundled with builds later.
fetch_fonts() {  # deps dir
    local D=$1
    NOTO_CJK_TAG=Sans2.004
    mkdir -p "$D/fonts"
    fetch_font() {  # url file
        [ -s "$D/fonts/$2" ] || { echo "== font $2"; curl -fL --retry 3 -o "$D/fonts/$2" "$1"; tools/verify-download.sh "$D/fonts/$2" "fonts/$2"; }
    }
    # a commit, not main (Fable C.4): config/deps.sha256 pins the file
    fetch_font https://github.com/notofonts/notofonts.github.io/raw/28b15b4b43b7bed62b5cf6e6b0b5ff5846270535/fonts/NotoSans/hinted/ttf/NotoSans-Regular.ttf NotoSans-Regular.ttf
    for r in JP SC TC KR; do
        fetch_font "https://github.com/notofonts/noto-cjk/raw/$NOTO_CJK_TAG/Sans/SubsetOTF/$r/NotoSans$r-Regular.otf" "NotoSans$r-Regular.otf"
    done
}


if [ "${1:-}" = android ]; then
    # Android: Dawn's prebuilt (Vulkan backend) and the SDL3 source tree (android/ builds it with the app, together
    # with SDL's Java classes); fonts are shared with the desktop deps. Needs nothing from the Android SDK.
    DEPS=build/deps-android
    mkdir -p "$DEPS"
    if [ ! -f "$DEPS/dawn/lib/libwebgpu_dawn.a" ]; then
        echo "== Dawn $DAWN_VERSION (dawn-android-aarch64)"
        rm -rf "$DEPS/dawn" "$DEPS/dawn.tmp"
        mkdir -p "$DEPS/dawn.tmp"
        curl -fL --retry 3 -o "$DEPS/dawn.tar.gz" \
            "https://github.com/encounter/dawn/releases/download/$DAWN_VERSION/dawn-android-aarch64.tar.gz"
        tools/verify-download.sh "$DEPS/dawn.tar.gz" "dawn-$DAWN_VERSION/dawn-android-aarch64.tar.gz"
        tar -xzf "$DEPS/dawn.tar.gz" -C "$DEPS/dawn.tmp"
        top=$(find "$DEPS/dawn.tmp" -name 'libwebgpu_dawn.*' -path '*/lib/*' | head -1)
        [ -n "$top" ] || { echo "fetch-deps: libwebgpu_dawn not found in the Dawn package" >&2; exit 1; }
        mv "$(dirname "$(dirname "$top")")" "$DEPS/dawn"
        rm -rf "$DEPS/dawn.tmp" "$DEPS/dawn.tar.gz"
    fi
    if [ ! -f "$DEPS/sdl-src/CMakeLists.txt" ]; then
        echo "== SDL3 $SDL_REF (source)"
        rm -rf "$DEPS/sdl-src"
        mkdir -p "$DEPS/sdl-src"
        curl -fL --retry 3 -o "$DEPS/sdl.tar.gz" "https://github.com/libsdl-org/SDL/archive/refs/tags/$SDL_REF.tar.gz"
        tools/verify-download.sh "$DEPS/sdl.tar.gz" "sdl-$SDL_REF.tar.gz"
        tar -xzf "$DEPS/sdl.tar.gz" -C "$DEPS/sdl-src" --strip-components=1
        rm -f "$DEPS/sdl.tar.gz"
    fi
    fetch_fonts "$DEPS/assets"  # -> build/deps-android/assets/fonts: packaged as APK assets
    echo "deps ready in $DEPS"
    exit 0
fi

if [ "${1:-}" = fonts ]; then  # the fonts only (the Windows build: tools/win/build.sh, CI; its Dawn and SDL come from build.sh)
    fetch_fonts "$DEPS"
    exit 0
fi

case "${1:-}$(uname -s)-$(uname -m)" in
    android*) ;;
    Linux-x86_64) DAWN_PKG=dawn-linux-x86_64 ;;
    Linux-aarch64) DAWN_PKG=dawn-linux-aarch64 ;;
    Darwin-arm64) DAWN_PKG=dawn-darwin-arm64 ;;
    *) echo "fetch-deps: unsupported host $(uname -s)-$(uname -m)" >&2; exit 1 ;;
esac

if [ ! -f "$DEPS/dawn/lib/libwebgpu_dawn.a" ]; then
    echo "== Dawn $DAWN_VERSION ($DAWN_PKG)"
    rm -rf "$DEPS/dawn" "$DEPS/dawn.tmp"
    mkdir -p "$DEPS/dawn.tmp"
    curl -fL --retry 3 -o "$DEPS/dawn.tar.gz" \
        "https://github.com/encounter/dawn/releases/download/$DAWN_VERSION/$DAWN_PKG.tar.gz"
    tools/verify-download.sh "$DEPS/dawn.tar.gz" "dawn-$DAWN_VERSION/$DAWN_PKG.tar.gz"
    tar -xzf "$DEPS/dawn.tar.gz" -C "$DEPS/dawn.tmp"
    # the archive may or may not have a top-level folder
    top=$(find "$DEPS/dawn.tmp" -name libwebgpu_dawn.a -path '*/lib/*' | head -1)
    [ -n "$top" ] || { echo "fetch-deps: libwebgpu_dawn.a not found in the Dawn package" >&2; exit 1; }
    mv "$(dirname "$(dirname "$top")")" "$DEPS/dawn"
    rm -rf "$DEPS/dawn.tmp" "$DEPS/dawn.tar.gz"
fi

# macOS: SDL3 is built for the same oldest macOS as the Makefile's MACOS_MIN; a library built for another
# target is rebuilt (the target is recorded next to it)
SDL_CMAKE_EXTRA=()
if [ "$(uname -sm)" = "Linux x86_64" ]; then SDL_CMAKE_EXTRA=(-DCMAKE_C_FLAGS=-march=x86-64); fi  # every processor (tools/linux/check-cpu.sh)
if [ "$(uname -s)" = Darwin ]; then
    MACOS_MIN=13.0
    SDL_CMAKE_EXTRA=(-DCMAKE_OSX_DEPLOYMENT_TARGET=$MACOS_MIN)
    [ "$(cat "$DEPS/sdl3/deployment-target" 2>/dev/null)" = "$MACOS_MIN" ] || rm -f "$DEPS/sdl3/lib/libSDL3.a"
fi
if [ ! -f "$DEPS/sdl3/lib/libSDL3.a" ]; then
    echo "== SDL3 $SDL_REF"
    rm -rf "$DEPS/sdl-src" "$DEPS/sdl-build" "$DEPS/sdl3"
    mkdir -p "$DEPS/sdl-src"
    curl -fL --retry 3 -o "$DEPS/sdl.tar.gz" "https://github.com/libsdl-org/SDL/archive/refs/tags/$SDL_REF.tar.gz"
    tools/verify-download.sh "$DEPS/sdl.tar.gz" "sdl-$SDL_REF.tar.gz"
    tar -xzf "$DEPS/sdl.tar.gz" -C "$DEPS/sdl-src" --strip-components=1
    cmake -S "$DEPS/sdl-src" -B "$DEPS/sdl-build" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_C_COMPILER=clang -DSDL_STATIC=ON -DSDL_SHARED=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF \
        -DSDL_EXAMPLES=OFF -DCMAKE_INSTALL_PREFIX="$PWD/$DEPS/sdl3" -DCMAKE_INSTALL_LIBDIR=lib ${SDL_CMAKE_EXTRA[@]+"${SDL_CMAKE_EXTRA[@]}"} \
        > "$DEPS/sdl-configure.log"
    cmake --build "$DEPS/sdl-build" -j"$(getconf _NPROCESSORS_ONLN)" > "$DEPS/sdl-build.log"
    cmake --install "$DEPS/sdl-build" > /dev/null
    [ -z "${MACOS_MIN:-}" ] || echo "$MACOS_MIN" > "$DEPS/sdl3/deployment-target"
    rm -rf "$DEPS/sdl.tar.gz"
fi
fetch_fonts "$DEPS"
echo "deps ready in $DEPS"
