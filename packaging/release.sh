#!/usr/bin/env bash
# After a release is published: writes the AUR and winget files for it, checksums included.
# Usage: release.sh PACKAGES_FOLDER OUTPUT_FOLDER
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
version=$(sed -n 's/^project(katib VERSION \([0-9.]*\).*/\1/p' "$here/../CMakeLists.txt")
sum() { sha256sum "$1" | cut -d' ' -f1; }
mkdir -p "$2/aur" "$2/winget"
sed -e "s/^pkgver=.*/pkgver=$version/" \
    -e "s/^sha256sums_x86_64=.*/sha256sums_x86_64=('$(sum "$1/Katib-x86_64.tar.xz")')/" \
    -e "s/^sha256sums_aarch64=.*/sha256sums_aarch64=('$(sum "$1/Katib-aarch64.tar.xz")')/" \
    -e '1d' "$here/aur/PKGBUILD" > "$2/aur/PKGBUILD"
for f in "$here"/winget/*.yaml; do
  sed -e "s/@VERSION@/$version/g" -e "s/@SHA256@/$(sum "$1/Katib-setup.exe" | tr a-f A-F)/" -e '1d' "$f" > "$2/winget/$(basename "$f")"
done
