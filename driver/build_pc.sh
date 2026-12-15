#!/bin/sh
# The engine and the streaming driver as a static library for this computer:
# build/obj/pc/libsbtdrv.a, for the desktop test of the Android app
# (android/test/run_desktop.sh), the ARM check, and the driver test.
#
#   sh driver/build_pc.sh
#
# CC  a C compiler for this computer (default cc; "zig cc" works too)
# AR  its ar (default ar; "zig ar" with Zig)
# OUT default build/obj/pc
set -e
cd "$(dirname "$0")/.."
CC=${CC:-cc}
AR=${AR:-ar}
OUT=${OUT:-build/obj/pc}
mkdir -p "$OUT"
for f in src/*.c nvda/dll/sbtdll.c driver/sbtdrv.c; do
    $CC -std=c89 -O2 -Wall -Wextra -pedantic -Iinclude -Isrc -Idriver -c "$f" -o "$OUT/$(basename "$f" .c).o"
done
rm -f "$OUT/libsbtdrv.a"
$AR rcs "$OUT/libsbtdrv.a" "$OUT"/*.o
echo "built $OUT/libsbtdrv.a"
