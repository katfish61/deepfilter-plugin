#!/bin/bash
# Build DeepFilter Denoise (AU + VST3, universal: Apple silicon + Intel) and copy it into ~/Library/Audio/Plug-Ins.
set -euo pipefail
cd "$(dirname "$0")"
export PATH="$HOME/.cargo/bin:$PATH"
# oldest macOS the plug-ins run on (for Rust, its C parts and CMake alike; without it they need the build Mac's own version)
export MACOSX_DEPLOYMENT_TARGET=11.0
TARGETS=(aarch64-apple-darwin x86_64-apple-darwin)
rustup target add "${TARGETS[@]}"
(cd rust/dfwrap && cargo build --release --locked "${TARGETS[@]/#/--target=}"
 mkdir -p target/universal
 lipo -create target/aarch64-apple-darwin/release/libdfwrap.a target/x86_64-apple-darwin/release/libdfwrap.a \
      -output target/universal/libdfwrap.a)
# local fixes to JUCE (patches/): applied once, skipped if already in
for p in patches/juce-*.patch; do
  git -C third_party/JUCE apply --check "../../$p" 2>/dev/null && git -C third_party/JUCE apply "../../$p" || true
done
# Build outside Documents: bundles left in this (iCloud-synced) folder ended up marked com.apple.quarantine, and macOS
# then hung or refused to load the new VST3.
BUILD="${BUILD:-$HOME/Library/Caches/deepfilter-denoise-build}"
cmake -S . -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET="$MACOSX_DEPLOYMENT_TARGET"
cmake --build "$BUILD"
