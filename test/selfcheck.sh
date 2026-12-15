#!/bin/sh
# The library's results for every command file in test/data, compared with results
# recorded in test/expected.sha256 (SHA-256 of test/api_test's output, line ends LF).
# Needs no original program. The recorded results were made by the library of commit
# 6e6d284, for which the README reports `make check` equal to SBTALKER.EXE in all
# 12,558 results. Use it after a change that must not change what the engine says.
# usage: sh test/selfcheck.sh   (after make test/api_test; `make selfcheck` does both)
DIR=$(dirname "$0")
mkdir -p "$DIR/out"
digest() {
    if command -v sha256sum >/dev/null 2>&1; then sha256sum; else shasum -a 256; fi | cut -d' ' -f1
}
status=0
while read -r sum name; do
    [ -n "$name" ] || continue
    "$DIR/api_test" <"$DIR/data/$name.cmd" | tr -d '\r' >"$DIR/out/$name.self"
    n=$(wc -l <"$DIR/out/$name.self" | tr -d ' ')
    if [ "$(digest <"$DIR/out/$name.self")" = "$sum" ]; then
        echo "PASS  $name  ($n results as recorded)"
    else
        echo "FAIL  $name"
        status=1
    fi
done <"$DIR/expected.sha256"
exit $status
