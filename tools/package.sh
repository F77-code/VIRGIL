#!/bin/bash
set -eu
dest="${1:?Specify a destination for the local test kit}"
mkdir -p "$dest"
cp VIRGIL.vst3 VIRGIL.exe VIRGIL-Check.exe "$dest/"
mkdir -p "$dest/scripts/VIRGIL" "$dest/tests"
root="$(cd "$(dirname "$0")/.." && pwd)"
cp "$root/scripts/VIRGIL/device_VIRGIL.py" "$dest/scripts/VIRGIL/"
cp "$root/tests/controller_test.py" "$dest/tests/"
