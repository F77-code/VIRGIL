#!/bin/bash
set -eu
export VIRGIL_SRC="$(cd "$(dirname "$0")/.." && pwd)"
cd "$1"
mkdir -p obj
"$VIRGIL_SRC/tools/build-resources"
echo juce_{core,core_CompilationTime,events,data_structures,graphics,graphics_Harfbuzz,graphics_Sheenbidi,gui_basics,gui_extra,audio_basics,audio_formats,audio_processors_headless,audio_processors_headless_ara,audio_processors} client | xargs -P 4 -n 1 "$VIRGIL_SRC/tools/cc"
"$VIRGIL_SRC/tools/build-plugin"
"$VIRGIL_SRC/tools/build-check"
bash "$VIRGIL_SRC/tools/package.sh" package
