#!/usr/bin/env bash
# Runs a command in the container that builds for linux or windows. The repository is
# at /katib, read only, and FOLDER at /build.
# Usage: packaging/run.sh linux|windows COMMAND...
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
system=$1; shift
tool=$(command -v podman || command -v docker)
folder=${FOLDER:-$HOME/.cache/katib-build/ct-$system}
mkdir -p "$folder"
$tool image inspect "katib-$system" > /dev/null 2>&1 || $tool build -q -t "katib-$system" -f "$here/$system.Dockerfile" "$here"
exec $tool run --rm -e JOBS -e TARGETS -e QT_ONLY -v "$here/..:/katib:ro" -v "$folder:/build" -w /build "katib-$system" "$@"
