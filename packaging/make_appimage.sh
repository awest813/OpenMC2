#!/usr/bin/env bash
# Makes an AppImage of a finished build. It runs on systems with the same or a newer glibc than this one,
# so build on an old system (CI uses Ubuntu 22.04).
#
# usage: packaging/make_appimage.sh <build directory> [<output directory>]
set -euo pipefail

command -v desktop-file-validate > /dev/null || { echo "desktop-file-validate is needed (package desktop-file-utils)"; exit 1; }

if [ $# -lt 1 ]; then echo "usage: $0 <build directory> [<output directory>]"; exit 2; fi
BUILD=$(realpath "$1")
OUT=$(realpath -m "${2:-.}")
SRC=$(cd "$(dirname "$0")/.." && pwd)
ARCH=$(uname -m)
export ARCH

LINUXDEPLOY_VERSION=1-alpha-20250213-2
APPIMAGETOOL_VERSION=1.9.0
RUNTIME_VERSION=20251108
case "$ARCH" in
    x86_64)
        LINUXDEPLOY_SHA=4648f278ab3ef31f819e67c30d50f462640e5365a77637d7e6f2ad9fd0b4522a
        APPIMAGETOOL_SHA=46fdd785094c7f6e545b61afcfb0f3d98d8eab243f644b4b17698c01d06083d1
        RUNTIME_SHA=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d ;;
    aarch64)
        LINUXDEPLOY_SHA=06706ac8189797dccd36bd384105892cb5e6e71f784f4df526cc958adc223cd6
        APPIMAGETOOL_SHA=04f45ea45b5aa07bb2b071aed9dbf7a5185d3953b11b47358c1311f11ea94a96
        RUNTIME_SHA=00cbdfcf917cc6c0ff6d3347d59e0ca1f7f45a6df1a428a0d6d8a78664d87444 ;;
    *) echo "no AppImage tools for $ARCH"; exit 1 ;;
esac

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

fetch() { # url file sha256
    curl -fsSL --retry 3 -o "$2" "$1"
    echo "$3  $2" | sha256sum -c --quiet
}
GH=https://github.com
fetch "$GH/linuxdeploy/linuxdeploy/releases/download/$LINUXDEPLOY_VERSION/linuxdeploy-$ARCH.AppImage" "$WORK/linuxdeploy" "$LINUXDEPLOY_SHA"
fetch "$GH/AppImage/appimagetool/releases/download/$APPIMAGETOOL_VERSION/appimagetool-$ARCH.AppImage" "$WORK/appimagetool" "$APPIMAGETOOL_SHA"
fetch "$GH/AppImage/type2-runtime/releases/download/$RUNTIME_VERSION/runtime-$ARCH" "$WORK/runtime" "$RUNTIME_SHA"
chmod +x "$WORK/linuxdeploy" "$WORK/appimagetool"
# no FUSE needed to run the tools
export APPIMAGE_EXTRACT_AND_RUN=1

APPDIR="$WORK/AppDir"
cmake --install "$BUILD" --component game --prefix "$APPDIR/usr/bin"
# documentation and licenses belong elsewhere, linuxdeploy would treat them as programs
mkdir -p "$APPDIR/usr/share/openmc2"
mv "$APPDIR/usr/bin/README.txt" "$APPDIR/usr/bin/licenses" "$APPDIR/usr/share/openmc2/"

# adds the libraries which can't be expected on every system, with their licenses
"$WORK/linuxdeploy" --appdir "$APPDIR" --executable "$APPDIR/usr/bin/mc2" --library "$APPDIR"/usr/bin/libmc2res_*.so \
    --desktop-file "$SRC/packaging/openmc2.desktop" --icon-file "$SRC/packaging/openmc2.svg"

VERSION=$("$BUILD/mc2" --version | sed -n 's/^OpenMC2 //p' || true)
mkdir -p "$OUT"
FILE="$OUT/openmc2-${VERSION:-unknown}-linux-$ARCH.AppImage"
"$WORK/appimagetool" --no-appstream --runtime-file "$WORK/runtime" "$APPDIR" "$FILE"
echo "$FILE"
