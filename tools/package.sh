#!/bin/bash
set -eu
dest="${1:?Specify a destination for the local test kit}"
mkdir -p "$dest"
cp VIRGIL.vst3 VIRGIL-Check.exe "$dest/"
