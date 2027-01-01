#!/usr/bin/env bash
# Tries the Windows packages with Wine, in the Windows container. Not as good as test-windows.ps1.
# Usage: test-wine.sh BUILD_FOLDER; pictures go to BUILD_FOLDER/pictures
set -uo pipefail
build=$(realpath "$1"); mkdir -p "$build/pictures"
work=$(mktemp -d); cd "$work"
export WINEPREFIX=$work/prefix HOME=$work WINEDEBUG=-all KATIB_SOURCE='Z:\katib' DISPLAY=:7
export LC_ALL=C.UTF-8 # or names of files cannot be Arabic
# Wine lacks one function for colour profiles, so this stands in for the library: no profiles.
export WINEDLLOVERRIDES='mscoree,mshtml=;mscms=n'
cat > mscms.c <<'C'
#define NONE(name) __declspec(dllexport) void *name(void) { return 0; }
NONE(OpenColorProfileW) NONE(CloseColorProfile) NONE(GetColorProfileFromHandle) NONE(WcsCreateIccProfile)
C
x86_64-w64-mingw32-gcc-win32 -shared -o mscms.dll mscms.c
Xvfb :7 -screen 0 1200x800x24 > /dev/null 2>&1 & server=$!
trap 'kill $server; wineserver -k 2> /dev/null' EXIT
sleep 1
timeout 60 wine wineboot -i > /dev/null 2>&1
failed=0
cp "$build"/app/test_*.exe .
for t in test_*.exe; do
  (QT_QPA_PLATFORM=offscreen timeout 90 wine "$t" -o "$t.log,txt" > "$t.err" 2>&1; echo "$t: exit $? $(grep -o '[0-9]* passed, [0-9]* failed' "$t.log")" > "$t.end") &
  tests="${tests:-} $!"
done
wait $tests
cat ./*.end
for t in test_*.exe; do grep -A3 -E '^FAIL|^QFATAL' "$t.log" | sed "s/^/$t: /" | cut -c1-250; done
# Wine has no recycle bin (IFileOperation::DeleteItem is E_NOTIMPL), so that one may fail.
grep -h '^FAIL' ./*.log | grep -v 'createRenameDelete.*deleteFile' && failed=1
grep -v 'exit 0' ./*.end | grep -v 'test_window.exe: exit 1 16 passed, 1 failed' && failed=1

printf '# مرحبا بالعالم\n\nHello **world**: كيف الحال؟\n\n- نقطة أولى فيها `code`\n- a speling mistake\n' > a.md
# The installer is a 32-bit program, which needs wine32. Without it, only the program is tried.
if [ -d "$WINEPREFIX/drive_c/windows/syswow64" ] && dpkg -l 'wine32*' 2> /dev/null | grep -q ^ii; then
  timeout 60 wine "$(ls "$build"/packages/Katib-setup.exe)" /S; echo "setup: exit $?"
  installed=$(find "$WINEPREFIX/drive_c/users" -path '*Programs/Katib/katib.exe')
  [ -n "$installed" ] || { echo "not installed"; exit 1; }
else
  mkdir portable; cp "$build"/packages/Katib-portable.exe portable/katib.exe; installed=$work/portable/katib.exe
fi
cp mscms.dll "$(dirname "$installed")"
for i in 1 2 3; do timeout 30 wine "$installed" --startup-time a.md 2> /dev/null; echo "program: exit $?"; done
timeout 12 wine "$installed" a.md > /dev/null 2>&1 & sleep 8
import -window root "$build/pictures/window.png"
wait $!
[ "$installed" = "$work/portable/katib.exe" ] && exit $failed
rm "$(dirname "$installed")/mscms.dll"
timeout 60 wine "$(dirname "$installed")/uninstall.exe" /S; sleep 4
[ -e "$(dirname "$installed")" ] && { echo "left behind:"; ls "$(dirname "$installed")"; failed=1; } || echo "removed cleanly"
exit $failed
