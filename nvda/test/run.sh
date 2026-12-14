#!/bin/sh
# Test the NVDA driver on Linux against stand-in NVDA modules (test/fakenvda):
# builds the DLL source as a shared library and loads it as lib/x64/sbtalker.dll.
set -e
cd "$(dirname "$0")"
rm -rf build && mkdir -p build/sbtalker/lib/x64
cp ../addon/synthDrivers/sbtalker/__init__.py build/sbtalker/
gcc -std=c89 -pedantic -Wall -Wextra -O2 -shared -fPIC ${SANITIZE} -I../../include -I../../src \
    -o build/sbtalker/lib/x64/sbtalker.dll ../dll/sbtdll.c ../../src/sbt_*.c
python3 test_driver.py
python3 stress.py
