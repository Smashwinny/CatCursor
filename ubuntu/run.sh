#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
mkdir -p tmp
export TMPDIR="$PWD/tmp"
if [[ ! -f tmp/buttons.so || ubuntu/buttons.c -nt tmp/buttons.so ]]; then
    gcc -Wall -O2 -shared -fPIC ubuntu/buttons.c -lXi -lX11 -o tmp/buttons-$$.so
    mv tmp/buttons-$$.so tmp/buttons.so
fi
exec /usr/bin/python3 ubuntu/catcursor.py "$@"
