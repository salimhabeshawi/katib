#!/usr/bin/env bash
# Packs a finished Linux build: an AppImage, and a .tar.xz that the AUR and Flatpak
# packages are made from. Runs in the Linux container.
# Usage: linux.sh BUILD_FOLDER OUTPUT_FOLDER
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
binary=$1/app/katib
out=$2
id=io.github.salimhabeshawi.katib
arch=$(uname -m)
version=$(sed -n 's/^project(katib VERSION \([0-9.]*\).*/\1/p' "$here/../CMakeLists.txt")
name=Katib-$version-$arch
file=Katib-$arch # without the version, so links to the latest release keep working
case $arch in
  x86_64) sha256=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d ;;
  aarch64) sha256=00cbdfcf917cc6c0ff6d3347d59e0ca1f7f45a6df1a428a0d6d8a78664d87444 ;;
esac
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$out"

root=$work/$name
install -Dm755 "$binary" "$root/bin/katib"
install -Dm644 "$here/$id.desktop" "$root/share/applications/$id.desktop"
install -Dm644 "$here/$id.metainfo.xml" "$root/share/metainfo/$id.metainfo.xml"
install -Dm644 "$here/../assets/icons/katib.png" "$root/share/icons/hicolor/512x512/apps/$id.png"
"$here/licences.sh" "$root/share/doc/katib"

# Libraries that some systems leave out. The rest come with every desktop.
mkdir -p "$root/lib/katib"
ldd "$binary" | awk '/=> \//{print $1, $3}' | while read -r lib path; do
  case $lib in
    libxcb-*|libxkbcommon*|libwayland-*|libffi*) cp -L "$path" "$root/lib/katib/$lib"; chmod 755 "$root/lib/katib/$lib" ;;
    libxcb.so.1|libX11.so.6|libX11-xcb.so.1|libXau.so.6|libfontconfig.so.1|libfreetype.so.6|libexpat.so.1|libz.so.1) ;;
    libbz2.so.1|libpng16.so.16|libuuid.so.1|libdbus-1.so.3|libsystemd.so.0|liblzma.so.5|liblz4.so.1|libcap.so.2|libmount.so.1|libblkid.so.1|libselinux.so.1|libpcre2-8.so.0|libgcrypt.so.20|libgpg-error.so.0|librt.so.1) ;;
    libc.so.6|libm.so.6|libdl.so.2|libpthread.so.0|libstdc++.so.6|libgcc_s.so.1) ;;
    *) echo "unexpected library: $lib" >&2; exit 1 ;;
  esac
done
for lib in "$root"/lib/katib/*; do strip --strip-unneeded "$lib"; patchelf --set-rpath '$ORIGIN' "$lib"; done
patchelf --set-rpath '$ORIGIN/../lib/katib' "$root/bin/katib"
tar -C "$work" --owner=0 --group=0 --sort=name -cJf "$out/$file.tar.xz" "$name"

# The AppImage: the same files behind a small program that mounts them.
app=$work/AppDir
mkdir "$app"
cp -r "$root" "$app/usr"
cp "$app/usr/share/applications/$id.desktop" "$app/usr/share/icons/hicolor/512x512/apps/$id.png" "$app"
ln -s "$id.png" "$app/.DirIcon"
ln -s usr/bin/katib "$app/AppRun"
curl -fsSL --retry 3 -o "$work/runtime" "https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-$arch"
echo "$sha256  $work/runtime" | sha256sum -c - > /dev/null
tar -C "$app" --owner=0 --group=0 --sort=name -c . | tar2sqfs -q -f -c zstd -X level=22 -b 1M "$work/files"
cat "$work/runtime" "$work/files" > "$out/$file.AppImage"
chmod +x "$out/$file.AppImage"
ls -l "$out"
