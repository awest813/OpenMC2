#!/usr/bin/env bash
# Publishes the packages made by CI as a GitHub release. Run by CI for version tags.
#
# usage: packaging/publish_release.sh <directory with the downloaded openmc2-* artifacts> <tag>
# With DRY_RUN=1 the files are prepared, but nothing is published.
set -euo pipefail

if [ $# -lt 2 ]; then echo "usage: $0 <artifacts directory> <tag>"; exit 2; fi
PACKAGES=$(realpath "$1")
TAG=$2
FILES="$PACKAGES/release"
mkdir -p "$FILES"

# downloading artifacts loses the executable permission, but so does downloading a release
cp "$PACKAGES"/openmc2-linux-x64-appimage/*.AppImage "$PACKAGES"/openmc2-linux-arm64-appimage/*.AppImage "$FILES/"
cd "$PACKAGES/openmc2-windows-x64"
DIR=$(ls)
[ -f "$DIR/mc2.exe" ] || { echo "no Windows package"; exit 1; }
zip -qr "$FILES/$DIR.zip" "$DIR"
cd "$FILES"
sha256sum -- *.AppImage *.zip > SHA256SUMS.txt
cat SHA256SUMS.txt

cat > "$PACKAGES/notes.md" <<NOTES
**The game data is not included.** Put the program into the folder which has it (\`system.cfg\`, the \`*.fst\` files,
\`data\` and \`assets\`).

* Windows: extract the zip file, copy the contents of the folder in it there, and start \`mc2.exe\`
* Linux: put the AppImage there, make it executable (\`chmod +x\`) and start it. \`x86_64\` is for PCs, \`aarch64\` for ARM

The first start only checks the graphics card and ends, start the game again after it. OpenGL 4.2 is needed.
NOTES

[ -n "${DRY_RUN:-}" ] && exit 0
if gh release view "$TAG" > /dev/null 2>&1; then
    # CI was run again for the same tag
    gh release upload "$TAG" --clobber -- *
else
    OPTIONS=()
    case "$TAG" in *-*) OPTIONS+=(--prerelease) ;; esac
    gh release create "$TAG" --verify-tag --title "OpenMC2 $TAG" --notes-file "$PACKAGES/notes.md" --generate-notes \
        "${OPTIONS[@]}" -- *
fi
