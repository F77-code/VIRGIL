#!/bin/bash
# Reuse the production JUCE objects, instrument all VIRGIL code in the test host.
set -eu
export VIRGIL_SRC="$(cd "$(dirname "$0")/.." && pwd)"
cd "$1"
mkdir -p coverage
export VIRGIL_COVERAGE=1
"$VIRGIL_SRC/tools/cc" "$VIRGIL_SRC/source/Plugin.cpp"
"$VIRGIL_SRC/tools/cc" "$VIRGIL_SRC/tests/Check.cpp"
"$VIRGIL_SRC/tools/link" -fprofile-instr-generate -Wl,--no-gc-sections gui1.o obj/juce_*.o coverage/{Plugin,Check}.cpp.o -o coverage/VIRGIL-Coverage.exe
