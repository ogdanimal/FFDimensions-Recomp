#!/usr/bin/env bash
# Build build/FFDimensions.app from build/ffd (run `make` first, or use `make app`).
# The bundle holds our code and the Noto fonts only; the player imports their own game files at first run.
set -euo pipefail
cd "$(dirname "$0")/.."
[ -x build/ffd ] || { echo "build/ffd missing: run make first" >&2; exit 1; }
APP=build/FFDimensions.app
rm -rf "$APP" build/icon
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources/fonts" build/icon/FFDimensions.iconset

cp build/ffd "$APP/Contents/MacOS/ffd"
# RC2 12-11: drop the debug map (N_SO / N_OSO stabs in __LINKEDIT name every source and object file with its build-machine path; `strings`
# skips that segment, so the old check missed them). -S keeps the global symbols (nm checks below use build/ffd anyway).
strip -S "$APP/Contents/MacOS/ffd" 2>/dev/null
cp build/deps/fonts/*.ttf build/deps/fonts/*.otf "$APP/Contents/Resources/fonts/"
cp tools/fonts/OFL.txt tools/fonts/OFL-CJK.txt "$APP/Contents/Resources/fonts/"   # the fonts' licences ship with them (OFL)
# no build-machine paths in the shipped binary (raw bytes, every segment); only Dawn's prebuilt CI paths (/Users/runner/) are allowed
if LC_ALL=C grep -aoE '/Users/[A-Za-z0-9_.-]+' "$APP/Contents/MacOS/ffd" | grep -v '^/Users/runner$' | grep -q .; then
  echo "the app's ffd carries build-machine paths:" >&2; LC_ALL=C grep -aoE '/Users/[A-Za-z0-9_.-]+' "$APP/Contents/MacOS/ffd" | sort | uniq -c >&2; exit 1; fi
# notices: + the 1.1.3 engine's (tools/v113/THIRD-PARTY-v113.txt) only when this ffd has it (docs/LAUNCHER.md section 8)
cp tools/mac/THIRD-PARTY.txt build/THIRD-PARTY-mac.txt
if nm build/ffd 2>/dev/null | grep " T _ffd113_main$" >/dev/null; then printf '\n' >> build/THIRD-PARTY-mac.txt; cat tools/v113/THIRD-PARTY-v113.txt >> build/THIRD-PARTY-mac.txt; fi
cp build/THIRD-PARTY-mac.txt "$APP/Contents/Resources/THIRD-PARTY.txt"

# icon: generated placeholder -> .icns
clang -O2 -o build/icon/mkicon tools/mkicon.c -lm
build/icon/mkicon build/deps/fonts/NotoSans-Regular.ttf build/icon/icon1024.png
IS=build/icon/FFDimensions.iconset
for s in 16 32 128 256 512; do
  sips -z $s $s build/icon/icon1024.png --out "$IS/icon_${s}x${s}.png" >/dev/null
  sips -z $((s*2)) $((s*2)) build/icon/icon1024.png --out "$IS/icon_${s}x${s}@2x.png" >/dev/null
done
iconutil -c icns "$IS" -o "$APP/Contents/Resources/FFDimensions.icns"

# the app's version = android/app/build.gradle's versionName / versionCode (one source for all packages; CI checks the tag against it)
VN=$(sed -n 's/^ *versionName "\(.*\)".*/\1/p' android/app/build.gradle | head -1); VC=$(sed -n 's/^ *versionCode \([0-9]*\).*/\1/p' android/app/build.gradle | head -1)
[ -n "$VN" ] && [ -n "$VC" ] || { echo "no versionName / versionCode in android/app/build.gradle" >&2; exit 1; }
# the binary's deployment target (LC_BUILD_VERSION minos) is the app's minimum system version
MINOS=$(otool -l build/ffd | awk '/LC_BUILD_VERSION/{f=1} f&&/minos/{print $2; exit}')
cat > "$APP/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleIdentifier</key><string>com.ffdimensions.recomp</string>
  <key>CFBundleName</key><string>FF Dimensions (recomp)</string>
  <key>CFBundleDisplayName</key><string>FF Dimensions (recomp)</string>
  <key>CFBundleExecutable</key><string>ffd</string>
  <key>CFBundleIconFile</key><string>FFDimensions</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleVersion</key><string>${VC}</string>
  <key>CFBundleShortVersionString</key><string>${VN}</string>
  <key>LSMinimumSystemVersion</key><string>${MINOS:-13.0}</string>
  <key>LSApplicationCategoryType</key><string>public.app-category.games</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>NSSupportsAutomaticGraphicsSwitching</key><true/>
</dict>
</plist>
PLIST

codesign --force --deep -s - "$APP"
codesign --verify --deep "$APP"
echo "built $APP"

# ---- distribution: build/dist/FFDimensions-macos-arm64-<version>.zip and .dmg (`make dist`) ----
if [ "${1:-}" = "dist" ]; then
  VER=$(git describe --tags --always --dirty 2>/dev/null || echo dev)  # Fable 5.5: a package from a changed tree says so
  NAME="FFDimensions-macos-arm64-$VER"
  # Fable R.1: a package is built with the test hooks OFF (make dist sets TEST_HOOKS=OFF). Only an OFF build carries testhooks.h's
  # "ignored" message: the shipped ffd, the 1.2.0 host object and (when linked in) the 1.1.3 engine object must all have it, so a hand
  # build or a later script edit that left them ON stops here.
  OFFMSG='this build has no test hooks (FFD_TEST_HOOKS=OFF)'
  HOOKS_ON=()
  LC_ALL=C grep -aqF "$OFFMSG" "$APP/Contents/MacOS/ffd" || HOOKS_ON+=("the app's ffd")
  LC_ALL=C grep -aqF "$OFFMSG" build/obj/CMakeFiles/ffd.dir/src/host/main_sdl.c.o 2>/dev/null || HOOKS_ON+=("the 1.2.0 host (build/obj)")
  if nm build/ffd 2>/dev/null | grep " T _ffd113_main$" >/dev/null; then
    LC_ALL=C grep -aqF "$OFFMSG" build/v113-hook/ffd113engine.o 2>/dev/null || HOOKS_ON+=("the 1.1.3 engine (build/v113-hook)"); fi
  [ ${#HOOKS_ON[@]} = 0 ] || { echo "test hooks ON in: ${HOOKS_ON[*]}: build the package with make dist (TEST_HOOKS=OFF)" >&2; exit 1; }
  tools/pack/check-version.sh "$APP/Contents/MacOS/ffd" || exit 1  # both engines in it are the version this package is for
  tools/pack/check-marker.sh "$APP/Contents/MacOS/ffd" || exit 1  # the pixel art download: what the program says = release/pack-source.txt
  DIST=build/dist
  rm -rf "$DIST"; mkdir -p "$DIST/stage"
  cp -R "$APP" "$DIST/stage/"
  cp build/THIRD-PARTY-mac.txt "$DIST/stage/THIRD-PARTY.txt"
  cp tools/mac/README-dist.txt "$DIST/stage/README.txt"  # both game versions; same layout as tools/win/README-dist.txt
  cp recomplauncher.json "$DIST/stage/recomplauncher.json"  # RecompLauncher: beside the .app at the top of the zip (docs/orch/RECOMPLAUNCHER-PLAN.md)
  # the zip and dmg hold the app and README.txt side by side in one folder
  mkdir -p "$DIST/$NAME"; mv "$DIST/stage/"* "$DIST/$NAME/"
  ditto -c -k --norsrc --noextattr --keepParent "$DIST/$NAME" "$DIST/$NAME.zip"
  hdiutil create -quiet -volname "FF Dimensions (recomp)" -srcfolder "$DIST/$NAME" -format UDZO -ov "$DIST/$NAME.dmg"
  rm -rf "$DIST/$NAME" "$DIST/stage"
  # no game files: nothing from the APKs (lib, obb, raw resources, apks) and no saves (as tools/win/package.sh)
  python3 - "$DIST/$NAME.zip" <<'PY'
import sys, zipfile
names = [n for n in zipfile.ZipFile(sys.argv[1]).namelist() if not n.endswith("/")]
bad = [n for n in names if n.lower().endswith((".so", ".obb", ".apk", ".dat", ".bin", ".ogg", ".png", ".blocks"))
       or "/raw/" in n or "/game/" in n or "ffd-data" in n]
app = "FFDimensions.app/Contents/"
allowed = {"README.txt", "THIRD-PARTY.txt", "recomplauncher.json", app + "MacOS/ffd", app + "Info.plist", app + "Resources/FFDimensions.icns",
           app + "Resources/THIRD-PARTY.txt", app + "_CodeSignature/CodeResources",
           app + "Resources/fonts/OFL.txt", app + "Resources/fonts/OFL-CJK.txt"}
extra = [n for n in names if n.split("/", 1)[1] not in allowed and not n.split("/", 1)[1].startswith(app + "Resources/fonts/Noto")]
for n in names: print("  " + n)
missing = [a for a in ("OFL.txt", "OFL-CJK.txt") if not any(n.endswith(app + "Resources/fonts/" + a) for n in names)]
missing += [a for a in ("recomplauncher.json",) if not any(n.split("/", 1)[1] == a for n in names if "/" in n)]
if bad or extra or missing: sys.exit("unexpected files in the zip: %s, missing: %s" % (bad + extra, missing))
print("zip ok: %d files, no game files" % len(names))
PY
  # Fable 5.1: no build-machine path or personal name anywhere in the zip or the dmg (raw bytes, as the Windows / Linux packages)
  python3 tools/pathcheck.py "$DIST/$NAME.zip" || { echo "pathcheck failed on the zip" >&2; exit 1; }
  MNT=$(mktemp -d "${TMPDIR:-/tmp}/ffddmg.XXXXXX")
  # up to three tries: a GitHub Mac is sometimes still busy with the new image (0.9.3's first run failed here without a reason; -quiet hides it)
  for i in 1 2 3; do
    if OUT=$(hdiutil attach -readonly -nobrowse -mountpoint "$MNT" "$DIST/$NAME.dmg" 2>&1); then break; fi
    echo "cannot mount the dmg to check it (try $i of 3): $OUT" >&2
    [ $i = 3 ] && exit 1
    sleep $((i * 5))
  done
  PC=0; python3 tools/pathcheck.py "$MNT" || PC=$?
  hdiutil detach -quiet "$MNT"; rmdir "$MNT" 2>/dev/null
  [ $PC = 0 ] || { echo "pathcheck failed on the dmg" >&2; exit 1; }
  ls -l "$DIST"
fi
