#!/bin/bash
# hidewin-check.sh: every source file that makes or shows a window, a box, a dialog or a browser goes through the guard of hidden test runs
# (src/host/hidewin.h): it includes it, itself or (an .inc) in the file that holds it. Text only. Exit 0 = all do
set -u; cd "$(dirname "$0")/../.." || exit 2; bad=0
CALLS='SDL_(CreateWindow|CreateWindowWithProperties|CreateWindowAndRenderer|ShowWindow|RaiseWindow|RestoreWindow|MinimizeWindow|MaximizeWindow|SetWindowFullscreen|FlashWindow|ShowOpenFileDialog|ShowSaveFileDialog|ShowOpenFolderDialog|ShowFileDialogWithProperties|ShowMessageBox|ShowSimpleMessageBox|OpenURL)|MessageBox[AW]?|ShowWindow(Async)?|SetForegroundWindow|BringWindowToTop|ShellExecute(Ex)?[AW]?|CreateProcess[AW]|AllocConsole|TaskDialog(Indirect)?'
own() { grep -qE '#include "(\.\./host/)?hidewin\.h"' "$1"; }
for f in $(grep -rlE "(^|[^A-Za-z_])($CALLS) *\(" src --include=*.c --include=*.h --include=*.cpp --include=*.inc | grep -v "src/host/hidewin\.\|src/third_party"); do
  n=$(sed 's,/\*.*\*/,,; s,//.*,,' "$f" | grep -cE "(^|[^A-Za-z_])($CALLS) *\("); [ "$n" = 0 ] && continue
  case $f in *.inc) ok=0; for p in $(grep -rl "#include \"$(basename "$f")\"" src); do own "$p" && ok=1; done;; *) own "$f" && ok=1 || ok=0;; esac
  [ $ok = 1 ] || { echo "FAIL $f: $n calls past src/host/hidewin.h"; bad=1; }
done
for c in SDL_CreateWindowWithProperties SDL_CreateWindowAndRenderer SDL_FlashWindow SDL_ShowFileDialogWithProperties; do grep -rqE "$c *\(" src --include=*.c --include=*.inc --include=*.cpp && { echo "FAIL $c is used and hidewin.h has no guard for it"; bad=1; }; done
[ $bad = 0 ] && echo "PASS every window, box and dialog goes through the guard of hidden runs"; exit $bad
