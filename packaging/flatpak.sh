#!/usr/bin/env bash
# Makes a .flatpak from the .tar.xz of linux.sh. Needs flatpak, and gets the runtime from Flathub.
# Usage: flatpak.sh KATIB.tar.xz OUTPUT_FOLDER
set -euo pipefail
id=io.github.salimhabeshawi.katib
runtime=25.08
archive=$(realpath "$1"); out=$(realpath "$2")
name=$(basename "$archive" .tar.xz)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
flatpak install --user --noninteractive flathub org.freedesktop.Platform//$runtime org.freedesktop.Sdk//$runtime > "$work/install.log" || { cat "$work/install.log"; exit 1; }
flatpak build-init "$work/app" $id org.freedesktop.Sdk org.freedesktop.Platform $runtime
tar -xJf "$archive" -C "$work/app/files" --strip-components=1
# Folders of Markdown files are opened, watched and searched, so it needs the files themselves.
flatpak build-finish "$work/app" --command=katib --socket=wayland --socket=fallback-x11 --share=ipc --filesystem=host \
  --talk-name=org.freedesktop.portal.Desktop > /dev/null
mkdir -p "$work/app/export/share"
cp -r "$work/app/files/share/applications" "$work/app/files/share/icons" "$work/app/files/share/metainfo" "$work/app/export/share"
flatpak build-export "$work/repo" "$work/app" > /dev/null
flatpak build-bundle --runtime-repo=https://dl.flathub.org/repo/flathub.flatpakrepo "$work/repo" "$out/$name.flatpak" $id
ls -l "$out/$name.flatpak"
