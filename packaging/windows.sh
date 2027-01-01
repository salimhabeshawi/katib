#!/usr/bin/env bash
# Packs a finished Windows build: a portable .exe and an installer. Runs in the Windows container.
# Usage: windows.sh BUILD_FOLDER OUTPUT_FOLDER
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
version=$(sed -n 's/^project(katib VERSION \([0-9.]*\).*/\1/p' "$here/../CMakeLists.txt")
out=$(realpath -m "$2")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$out"
# Everything has to be inside, apart from what Windows has.
if x86_64-w64-mingw32-objdump -p "$1/app/katib.exe" | grep -E "DLL Name: lib"; then echo "needs these too" >&2; exit 1; fi
cp "$1/app/katib.exe" "$out/Katib-portable.exe"
"$here/licences.sh" "$work/licences"
makensis -V2 -INPUTCHARSET UTF8 -DVERSION="$version" -DBINARY="$(realpath "$1/app/katib.exe")" -DLICENCES="$work/licences" \
  -DICON="$here/katib.ico" -DOUTPUT="$out/Katib-setup.exe" "$here/windows.nsi"
ls -l "$out"
