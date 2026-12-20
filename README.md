# DeepFilter Denoise

A speech noise-reduction plug-in (AU and VST3 on macOS; AAX for Pro Tools to follow) built on
[DeepFilterNet 3](https://github.com/Rikorose/DeepFilterNet) by Hendrik Schröter et al.

- **Max reduction** 3–60 dB, or **Full** (no limit). Sets the most it takes off, so the background stays natural.
  Measured: 6 → 6.0 dB, 18 → 18.0 dB, Full → about 48 dB on steady noise.
- **Mix** (cleaned vs original, kept in time with each other) and **Output** (±12 dB).
- **Any session rate from 8 to 192 kHz** (a multiple of 100 Hz: 44.1, 48, 88.2, 96, 176.4, 192 kHz...). The model
  runs at 48 kHz; at other rates the wrapper resamples to and from it (rubato, in 10 ms blocks).
- **Delay: 40 ms at 48 kHz (1920 samples)**, about 50 ms at other rates (44.1 kHz: 2278 samples; 96 kHz: 4800),
  reported to the host, which compensates on playback. The original is delayed the same when bypassed and at
  Mix 0, so switching never moves the audio. The resampling delay is padded to whole samples, so Mix blends
  without comb filtering (`cargo test --release` in rust/dfwrap checks this at six rates).
- Mono or stereo (each channel cleaned separately). About 8% of one core of a 2020 Intel i5 per channel.

## Build (macOS)
Needs Xcode command-line tools, CMake, Ninja and Rust (`rustup`). The sources it builds on go in `third_party/`:
```
git clone --depth 1 --branch v0.5.6 https://github.com/Rikorose/DeepFilterNet.git third_party/DeepFilterNet
git clone --depth 1 --branch 8.0.4  https://github.com/juce-framework/JUCE.git     third_party/JUCE
./build.sh     # -> ~/Library/Audio/Plug-Ins/Components and VST3
```
`rust/dfwrap` is a small C interface to DeepFilterNet. It uses the model compiled into the library, so there's
no model file to ship. It catches any Rust panic so a failure can't take the host down. Its `Cargo.lock` pins
`time` 0.3.36: the 0.3.28 in DeepFilterNet's lock file doesn't compile with current Rust.

The build is for this Mac's architecture only (`CMAKE_OSX_ARCHITECTURES` in `build.sh`). A universal build
needs the Rust library built for both `x86_64-apple-darwin` and `aarch64-apple-darwin`, joined with `lipo`.

## Tests (`tools/`)
- `dfwtest.c`: speed and delay of the library on its own (`clang -O2 dfwtest.c ../rust/dfwrap/target/release/libdfwrap.a -framework Security -framework CoreFoundation`).
- `limtest.c`: checks that the reduction limit is exact.
- `render.swift [rate]`: renders noisy speech (`say` + synthetic hiss, rumble and hum) through the installed AU and
  checks that the delay matches the report to the sample and how much noise is removed. It writes
  `out/noisy.wav` and `out/cleaned-*.wav`. AU parameters are 0–1, so the test converts the values.
- `auval -v aufx Dfn3 Ktny`: Apple's AU validation.

## AAX (Pro Tools)
The AAX SDK 2.10.0 (from my.avid.com, not redistributed) goes in `third_party/aax/aax-sdk-2-10-0`; when it's
there, `build.sh` also builds the AAX. The unsigned `.aaxplugin` stays in `build/aax-unsigned/`, not in the
system plug-ins folder: only the **Pro Tools Developer** build loads unsigned plug-ins. Retail Pro Tools needs it
signed with PACE's tools (Avid's request: audiosdk@avid.com). Avid's AAX Validator (DSH) is a separate download
from my.avid.com. Results here (DSH 2024.6, x86_64): all tests pass except `test.cycle_counts` (HDX DSP plug-ins
only; nothing to run on a Native plug-in without HDX) and `test.page_table.load` ("Failed to load page tables
library": the validator's own library; page tables are optional control-surface layouts).

## Local fixes to JUCE (`patches/`, applied by `build.sh`)
- `juce-au-string-from-current-value.patch`: JUCE 8.0.4's AU crashed the host when asked for a control's text
  without a value, which Apple's API defines as "the current value".

## Licences
DeepFilterNet: MIT or Apache-2.0. JUCE 8: AGPLv3, or JUCE's own licence (free Starter tier). This project's
licence is still to be chosen. Sharing builds of it under JUCE's AGPL option means publishing this source under
AGPLv3.
