#!/bin/bash
# Build DeepFilter Denoise (AU + VST3) and copy it into ~/Library/Audio/Plug-Ins.
set -euo pipefail
cd "$(dirname "$0")"
export PATH="$HOME/.cargo/bin:$PATH"
(cd rust/dfwrap && cargo build --release)
# local fixes to JUCE (patches/): applied once, skipped if already in
for p in patches/juce-*.patch; do
  git -C third_party/JUCE apply --check "../../$p" 2>/dev/null && git -C third_party/JUCE apply "../../$p" || true
done
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=x86_64
cmake --build build
