#!/bin/sh
# Cross-build the SBTalker NVDA add-on on Linux/macOS with the MinGW-w64
# cross compilers (e.g. Debian/Ubuntu: apt install gcc-mingw-w64 zip).
# Same result as build_addon.bat.
set -e
cd "$(dirname "$0")"
CC32=${CC32:-i686-w64-mingw32-gcc}
CC64=${CC64:-x86_64-w64-mingw32-gcc}
DRV=addon/synthDrivers/sbtalker
SRC="dll/sbtdll.c ../src/sbt_engine.c ../src/sbt_translate.c ../src/sbt_trans_data.c ../src/sbt_synth.c ../src/sbt_synth_data.c"
FLAGS="-std=c89 -O2 -Wall -I../include -I../src -shared -static -static-libgcc -s"
mkdir -p $DRV/lib/x86 $DRV/lib/x64
echo "Building 32-bit engine..."
$CC32 $FLAGS -o $DRV/lib/x86/sbtalker.dll $SRC
echo "Building 64-bit engine..."
$CC64 $FLAGS -o $DRV/lib/x64/sbtalker.dll $SRC
VERSION=$(sed -n 's/^version *= *//p' addon/manifest.ini)
OUT=sbtalker-$VERSION.nvda-addon
rm -f "$OUT"
(cd addon && zip -qr -X "../$OUT" manifest.ini synthDrivers doc -x '*__pycache__*')
echo "Built $OUT"
