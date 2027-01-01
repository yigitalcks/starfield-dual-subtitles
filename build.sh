#!/bin/sh
# Builds the plugin, the test programs (build/) and the zip for Vortex (dist/).
# Needs clang, lld, zip and Wine's headers and import libraries. Their folders on other systems than Arch Linux:
#   WINE_INCLUDE=/usr/include/wine/wine WINE_LIB=/usr/lib/x86_64-linux-gnu/wine/x86_64-windows ./build.sh
set -eu
cd "$(dirname "$0")"

VERSION=1.6.1 # the only place; a release needs the tag v1.6.1

WINE_INCLUDE=${WINE_INCLUDE:-/usr/include/wine}
WINE_LIB=${WINE_LIB:-/usr/lib/wine/x86_64-windows}
for needed in "$WINE_INCLUDE/windows/windows.h" "$WINE_LIB/libkernel32.a"; do
  [ -f "$needed" ] || { echo "Not found: $needed (set WINE_INCLUDE and WINE_LIB)" >&2; exit 1; }
done

# 1.6.1 -> 10601, the number that SFSE writes into its log
PLUGIN_VERSION=$(echo "$VERSION" | awk -F. '{ print $1 * 10000 + $2 * 100 + $3 }')
LIBS="$WINE_LIB/libkernel32.a $WINE_LIB/libuser32.a $WINE_LIB/libshell32.a"
# A Windows DLL without the C library: -ffreestanding -nostdinc -fno-stack-protector -mno-stack-arg-probe
FLAGS="--target=x86_64-w64-windows-gnu -O2 -ffreestanding -fno-stack-protector -mno-stack-arg-probe -fms-extensions
  -nostdinc -isystem $(clang -print-resource-dir)/include -isystem $WINE_INCLUDE/msvcrt -isystem $WINE_INCLUDE/windows
  -D_ACRTIMP= -D_CRTIMP= -DVERSION=\"$VERSION\" -DPLUGIN_VERSION=$PLUGIN_VERSION
  -Wall -Wextra -Wno-missing-field-initializers -Wno-unknown-pragmas -Wno-ignored-pragma-intrinsic -Wno-inconsistent-dllimport"

rm -rf build/obj build/pkg
mkdir -p build/obj build/pkg/SFSE/Plugins dist

# The plugin: every file in src/ is compiled by itself, then all are linked together.
for file in src/*.c; do
  clang $FLAGS -c "$file" -o "build/obj/$(basename "$file" .c).o"
done
lld-link /dll /out:build/DualSubtitles.dll /entry:DllMain /nodefaultlib /subsystem:windows /Brepro build/obj/*.o $LIBS

# The test programs include the files of src/ themselves.
for name in unit game bench; do
  clang $FLAGS -Wno-unused-function -c "test/$name.c" -o "build/$name.obj"
  lld-link "/out:build/$name.exe" /entry:start /nodefaultlib /subsystem:console "build/$name.obj" $LIBS
done

cp build/DualSubtitles.dll build/pkg/SFSE/Plugins/
zip="dist/Dual Subtitles $VERSION.zip"
rm -f "$zip"
(cd build/pkg && zip -qrX "../../$zip" SFSE)
echo "$zip"
