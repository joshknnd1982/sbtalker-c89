#!/bin/sh
# Compare the library with the original SBTALKER.EXE running in the oracle
# emulator, for every command file in test/data.
# usage: sh test/run_checks.sh path/to/SBTALKER.EXE
ORIG=${1:-SBTALKER.EXE}
DIR=$(dirname "$0")
mkdir -p "$DIR/out"
status=0
for f in "$DIR"/data/*.cmd; do
    b=$(basename "$f" .cmd)
    "$DIR/oracle/sbemu" "$ORIG" < "$f" > "$DIR/out/$b.orig" || { echo "oracle failed on $b"; status=1; continue; }
    "$DIR/api_test" < "$f" > "$DIR/out/$b.lib"
    n=$(wc -l < "$DIR/out/$b.orig")
    if cmp -s "$DIR/out/$b.orig" "$DIR/out/$b.lib"; then
        echo "PASS  $b  ($n results identical)"
    else
        echo "FAIL  $b"; status=1
    fi
done
exit $status
