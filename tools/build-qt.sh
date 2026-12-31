#!/usr/bin/env bash
# Builds the small static Qt that Katib links against, then Katib itself.
# Usage: tools/build-qt.sh [linux|windows] [FOLDER]   (default ~/.cache/katib-build, about 3 GB)
# For windows it needs MinGW-w64, as in packaging/windows.Dockerfile.
# Safe to run again: finished parts are skipped. TARGETS says what to build of Katib;
# with QT_ONLY=1 it stops after Qt.
set -euo pipefail
version=6.12.1
sha256=cd837bb9fd631e20439a04eaa0c2f252f19ad92fdf5adf10229d0fbc2fab2d53
svg_sha256=6a7157a9a0556a129ae6582c7fbe57a0d6c0b83083cfcbd38d5d4a93b30c46e1
system=${1:-linux}
here=$(cd "$(dirname "$0")/.." && pwd)
dir=${2:-$HOME/.cache/katib-build}
jobs=${JOBS:-$(( $(nproc) > 2 ? $(nproc) - 2 : 1 ))}
src=$dir/qtbase-everywhere-src-$version
mkdir -p "$dir" && cd "$dir"

fetch() { # MODULE CHECKSUM
  local name=$1-everywhere-src-$version.tar.xz
  [ -e "$name" ] || { curl -fL --retry 3 -sS -o "$name.part" \
    "https://download.qt.io/official_releases/qt/${version%.*}/$version/submodules/$name" && mv "$name.part" "$name"; }
  echo "$2  $name" | sha256sum -c -
  tar xf "$name"
}

if [ ! -e qt/.done ] && [ ! -e "$src/.patched" ]; then
  fetch qtbase $sha256
  for p in "$here"/patches/qtbase-*.patch; do patch -d "$src" -p1 < "$p"; done
  touch "$src/.patched"
fi

# build FOLDER OPTIONS...: configures, builds and installs Qt in FOLDER.
build() {
  local out=$dir/$1; shift
  [ -e "$out/.done" ] && return
  mkdir -p "$out-build" && cd "$out-build"
  "$src/configure" -static -release -optimize-size -prefix "$out" -opensource -confirm-license \
    -nomake examples -nomake tests -no-opengl -no-openssl -no-icu -no-glib -no-feature-network \
    -no-feature-sql -no-feature-androiddeployqt -no-feature-vulkan -no-feature-zstd \
    -no-feature-textmarkdownreader -no-feature-textmarkdownwriter -no-feature-sessionmanager \
    -no-feature-system-libb2 \
    -qt-zlib -qt-libpng -qt-libjpeg -qt-harfbuzz -qt-pcre -qt-freetype -qt-doubleconversion \
    "$@" > configure.log 2>&1 || { tail -20 configure.log; exit 1; }
  nice cmake --build . --parallel "$jobs" > build.log 2>&1 || { grep -A3 -m5 -E "error|undefined" build.log; exit 1; }
  cmake --install . > install.log 2>&1
  touch "$out/.done"
  cd "$dir"
}

if [ "$system" = windows ]; then
  # Qt's own tools, which have to run here.
  build qt-host -no-dbus -no-feature-xcb -no-feature-wayland -no-feature-testlib -no-feature-printsupport
  build qt -qt-host-path "$dir/qt-host" -no-dbus -- \
    -DCMAKE_TOOLCHAIN_FILE="$here/packaging/mingw.cmake"
else
  build qt -dbus-runtime -no-gtk -no-cups -no-evdev -no-libinput -no-tslib -no-mtdev -no-libudev \
    -no-feature-eglfs -no-feature-linuxfb -no-feature-vnc -no-feature-liburing -no-feature-journald
fi

# For SVG images.
if [ ! -e qt/.svg ]; then
  fetch qtsvg $svg_sha256
  qt/bin/qt-cmake -S qtsvg-everywhere-src-$version -B qtsvg-build -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel -DQT_BUILD_EXAMPLES=OFF -DQT_BUILD_TESTS=OFF > svg.log 2>&1 || { tail -20 svg.log; exit 1; }
  nice cmake --build qtsvg-build --parallel "$jobs" >> svg.log 2>&1 || { grep -A3 -m5 -E "error|undefined" svg.log; exit 1; }
  cmake --install qtsvg-build >> svg.log 2>&1
  touch qt/.svg
fi

[ -z "${QT_ONLY:-}" ] || exit 0
qt/bin/qt-cmake -S "$here" -B app -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel > app.log
nice cmake --build app --parallel "$jobs" --target ${TARGETS:-katib} > app-build.log 2>&1 || { grep -A5 -m5 -E "error|undefined" app-build.log; exit 1; }
