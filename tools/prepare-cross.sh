#!/bin/bash
# Prepare a private build directory. Never run the plugin on the build host.
set -eu
export VIRGIL_SRC="$(cd "$(dirname "$0")/.." && pwd)"
mkdir -p "$1"
cd "$1"
test ! -e JUCE-8.0.12 || { echo "Use a fresh build directory"; exit 1; }
curl -L --fail https://github.com/mstorsjo/llvm-mingw/releases/download/20261215/llvm-mingw-20261215-ucrt-macos-universal.tar.xz -o llvm.tar.xz
curl -L --fail https://codeload.github.com/juce-framework/JUCE/tar.gz/refs/tags/8.0.12 -o juce.tar.gz
echo 'b4351e7d29b9b0a706802a29e9006b0c617e06608d8d781d521d463c783bf46c  llvm.tar.xz
dec1a8baee5aaec4502b717a421b850e257ab7e9c2efd03766185ec1957cf102  juce.tar.gz' | shasum -c - -a 256
mkdir -p llvm obj
tar xf llvm.tar.xz -C llvm --strip-components=1
tar xf juce.tar.gz
git clone --branch releases/2.2.0 --depth 1 https://github.com/Celemony/ARA_SDK.git ara22
test "$(git -C ara22 rev-parse HEAD)" = e723ce48a917b1ce2d7851c78e468f36b51ea151
git -C ara22 submodule update --init --depth 1 ARA_API ARA_Library
# Local experimental LLVM-MinGW port, not supported upstream. No SDK changes for MSVC.
m=JUCE-8.0.12/modules
sed -i '' 's/#error "MinGW is not supported. Please use an alternative compiler."/#define JUCE_64BIT 1/' "$m/juce_core/system/juce_TargetPlatform.h"
sed -i '' 's/__uuidof (device)/__uuidof (IDXGIDevice)/g;s/__uuidof (surface)/__uuidof (IDXGISurface)/g' "$m/juce_graphics/native/juce_DirectX_windows.cpp" "$m/juce_gui_basics/native/juce_Direct2DHwndContext_windows.cpp"
bash "$VIRGIL_SRC/tools/cross-build.sh" "$PWD"
