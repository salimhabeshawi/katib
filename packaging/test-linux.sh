#!/bin/sh
# Tries the packages on a plain system, inside a container of it.
# Usage: test-linux.sh PACKAGES_FOLDER [TESTS_FOLDER]
# Installs only what every desktop has, then: the program starts, on X11, from the .tar.xz
# and from the AppImage, and the tests pass.
set -eu
packages=$1; tests=${2:-}
{
if command -v Xvfb; then :
elif command -v apt-get; then
  apt-get update; DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends xvfb libfontconfig1 libx11-xcb1 libdbus-1-3 xz-utils
elif command -v dnf; then
  dnf install -y --setopt=install_weak_deps=False xorg-x11-server-Xvfb fontconfig libX11 libX11-xcb dbus-libs xz tar
elif command -v pacman; then
  pacman -Syu --noconfirm xorg-server-xvfb fontconfig libx11 dbus xz
elif command -v zypper; then
  zypper -n install --no-recommends xorg-x11-server-Xvfb fontconfig libX11-6 libX11-xcb1 libdbus-1-3 xz tar gzip
fi; } > /tmp/install.log 2>&1 || { tail -20 /tmp/install.log; exit 1; }
. /etc/os-release
arch=$(uname -m)
cd /tmp
tar -xJf "$packages/Katib-$arch.tar.xz"
"$packages/Katib-$arch.AppImage" --appimage-extract > /dev/null
printf '# مرحبا\n\nHello, **world**: كيف الحال؟\n' > a.md
Xvfb :9 -screen 0 1200x800x24 > /dev/null 2>&1 & server=$!
trap 'kill $server' EXIT
sleep 2
export DISPLAY=:9 HOME=/tmp LANG=C.UTF-8
for program in ./Katib-*/bin/katib ./squashfs-root/AppRun; do
  missing=$(ldd "$(readlink -f $program)" | grep "not found" || true)
  [ -z "$missing" ] || { echo "$PRETTY_NAME: $missing"; exit 1; }
  best=99999
  for i in 1 2 3 4 5; do
    ms=$(timeout 20 "$program" --startup-time a.md | sed -n 's/first paint \([0-9]*\) ms/\1/p')
    [ "$ms" -lt "$best" ] && best=$ms
  done
  echo "$PRETTY_NAME: $program starts in $best ms"
  [ "$best" -le "${MOST_MS:-1000}" ] || { echo "too slow"; exit 1; }
done
# The test programs are not packed, so they borrow the libraries of the package.
export LD_LIBRARY_PATH="$(echo "$PWD"/Katib-*/lib/katib)"
[ -z "$tests" ] || for t in "$tests"/test_*; do
  [ -x "$t" ] && [ -f "$t" ] || continue
  QT_QPA_PLATFORM=offscreen timeout 120 "$t" > t.log 2>&1 || { echo "$PRETTY_NAME: $(basename "$t") failed"; grep -A3 -E "^FAIL|error" t.log; exit 1; }
  echo "$PRETTY_NAME: $(basename "$t") $(grep -o '[0-9]* passed, [0-9]* failed' t.log)"
done
