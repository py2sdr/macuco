#!/bin/bash
# Build a Macuco AppImage.
# Run from the macuco directory. Downloads linuxdeploy and its Qt plugin on the
# first run. Builds with generic x86-64 code (-DEP4_NATIVE=OFF) so the AppImage
# runs on any x86-64 Linux. Pass --native to rebuild with -march=native
# for development afterward.
set -euo pipefail

# Build with generic code for portability.
cmake -S . -B build -DEP4_NATIVE=OFF
cmake --build build

APPDIR=build/AppDir
TOOLS=build/appimage-tools

mkdir -p "$TOOLS"

# Download linuxdeploy and the Qt plugin if missing.
if [ ! -x "$TOOLS/linuxdeploy" ]; then
  echo "Downloading linuxdeploy..."
  curl -fL -o "$TOOLS/linuxdeploy" \
    https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage
  chmod +x "$TOOLS/linuxdeploy"
fi
if [ ! -x "$TOOLS/linuxdeploy-plugin-qt" ]; then
  echo "Downloading linuxdeploy-plugin-qt..."
  curl -fL -o "$TOOLS/linuxdeploy-plugin-qt" \
    https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-x86_64.AppImage
  chmod +x "$TOOLS/linuxdeploy-plugin-qt"
fi

# Clean any previous AppDir.
rm -rf "$APPDIR"
mkdir -p "$APPDIR/usr/bin" "$APPDIR/usr/share/icons/hicolor/256x256/apps"

# Install the binary and icon.
cp build/macuco "$APPDIR/usr/bin/"
build/macuco --dump-icon "$APPDIR/usr/share/icons/hicolor/256x256/apps/macuco.png"

# Run linuxdeploy with the Qt plugin.
export QMAKE=qmake6
export PATH="$TOOLS:$PATH"
"$TOOLS/linuxdeploy" --appdir "$APPDIR" \
  --desktop-file macuco.desktop \
  --plugin qt \
  --output appimage

# Optionally restore the native build for development.
if [ "${1-}" = "--native" ]; then
  echo "Rebuilding with -march=native..."
  cmake -S . -B build
  cmake --build build
fi

echo ""
echo "Done. The AppImage is in the current directory."
ls -lh Macuco-*.AppImage 2>/dev/null
