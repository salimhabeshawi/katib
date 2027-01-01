#!/usr/bin/env bash
# Collects the licences of everything inside the program. Usage: licences.sh FOLDER
set -euo pipefail
third=$(cd "$(dirname "$0")/../third_party" && pwd)
mkdir -p "$1"
cp "$third"/licences/* "$third"/dictionaries/*-licence.txt "$1"
cp "$third/dictionaries/README.md" "$1/dictionaries.md"
cp "$third/words/README.md" "$1/words.md"
cp "$third/hunspell/license.hunspell" "$1/hunspell.txt"
cp "$third/md4c/LICENSE.md" "$1/md4c-LICENSE.md"
for f in "$third"/fonts/*-OFL.txt; do cp "$f" "$1/fonts-$(basename "$f")"; done
