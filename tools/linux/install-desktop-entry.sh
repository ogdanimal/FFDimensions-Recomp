#!/bin/sh
# Adds Final Fantasy Dimensions (recomp) to this user's application menu, pointing at this folder.
# Undo: rm ~/.local/share/applications/ffdimensions.desktop ~/.local/share/icons/hicolor/256x256/apps/ffdimensions.png
set -e
here=$(cd "$(dirname "$0")" && pwd)
apps=${XDG_DATA_HOME:-$HOME/.local/share}/applications
icons=${XDG_DATA_HOME:-$HOME/.local/share}/icons/hicolor/256x256/apps
mkdir -p "$apps" "$icons"
cp "$here/ffdimensions.png" "$icons/ffdimensions.png"
sed -e "s|^Exec=.*|Exec=\"$here/ffd\"|" -e "s|^Icon=.*|Icon=$icons/ffdimensions.png|" -e "/^Icon=/a Path=$here" \
    "$here/ffdimensions.desktop" > "$apps/ffdimensions.desktop"
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$apps" 2>/dev/null || true
echo "added $apps/ffdimensions.desktop"
