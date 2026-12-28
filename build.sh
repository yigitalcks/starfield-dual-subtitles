#!/bin/sh
# Needs clang, lld and wine (headers + import libraries). Output: build/ and the Vortex zip in dist/
set -e; cd "$(dirname "$0")"; mkdir -p build dist
L=/usr/lib/wine/x86_64-windows
F="--target=x86_64-w64-windows-gnu -O2 -ffreestanding -fno-stack-protector -mno-stack-arg-probe -fms-extensions -nostdinc -isystem $(clang -print-resource-dir)/include -isystem /usr/include/wine/msvcrt -isystem /usr/include/wine/windows -Wall -Wno-misleading-indentation -Wno-unknown-pragmas -Wno-ignored-pragma-intrinsic -Wno-unused-function -Wno-inconsistent-dllimport"
K="$L/libkernel32.a $L/libuser32.a $L/libshell32.a"
clang $F -c src/dualsubs.c -o build/dualsubs.o
lld-link /dll /out:build/DualSubtitles.dll /entry:DllMain /nodefaultlib /subsystem:windows /Brepro build/dualsubs.o $K
clang $F -c test/test.c -o build/test.o
lld-link /out:build/test.exe /entry:start /nodefaultlib /subsystem:console build/test.o $K
clang $F -c test/bench.c -o build/bench.o
lld-link /out:build/bench.exe /entry:benchStart /nodefaultlib /subsystem:console build/bench.o $K
rm -rf build/pkg; mkdir -p build/pkg/SFSE/Plugins; cp build/DualSubtitles.dll build/pkg/SFSE/Plugins/
(cd build/pkg && zip -qr "../../dist/Dual Subtitles 1.4.9.zip" SFSE)
