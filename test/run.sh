#!/bin/sh
# Runs the tests under Wine. Run ./build.sh first.
#   test/run.sh                       tests that need no game (these also run on GitHub)
#   test/run.sh <Starfield folder>    also checks every line of the installed game's dialogue, and the speed
set -eu
cd "$(dirname "$0")/.."

# A Wine of its own, whose Documents folder is not the real one: the tests write a settings file there.
export HOME="$PWD/build/home" WINEPREFIX="$PWD/build/wine" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml="
unset XDG_CONFIG_HOME XDG_DOCUMENTS_DIR
if [ ! -f "$WINEPREFIX/system.reg" ]; then
  mkdir -p "$HOME"
  wineboot -i >/dev/null 2>&1
fi

windows() { printf 'Z:%s' "$1" | tr / '\\'; }

rm -rf build/data
mkdir -p build/data
wine build/unit.exe "$(windows "$PWD/build/data/")"
[ $# -gt 0 ] || exit 0

game=$(windows "${1%/}/")
wine build/game.exe "$game" "$(windows "$PWD/build/lines.bin")"
python3 test/verify.py "$1" build/lines.bin
rm build/lines.bin
wine build/bench.exe "$game"
