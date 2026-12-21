#!/bin/bash
set -eu
"$VIRGIL_SRC/tools/cc" "$VIRGIL_SRC/tools/Import.cpp"
llvm/bin/x86_64-w64-mingw32-windres -I "$VIRGIL_SRC/scripts/VIRGIL" -I "$VIRGIL_SRC/tools" "$VIRGIL_SRC/tools/midi.rc" -o obj/midi.o
"$VIRGIL_SRC/tools/link" -mwindows obj/midi.o obj/Import.cpp.o -o VIRGIL.exe
llvm/bin/llvm-strip VIRGIL.exe
