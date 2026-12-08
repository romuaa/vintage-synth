#!/usr/bin/env bash
# macOS row: both plugin binaries must be universal (x86_64 and arm64). Run from the workspace root after the build.
# Per plugin: "<CMake target>|<product name>" (bundle: build/<target>_artefacts/Release/VST3/<product>.vst3).
set -euo pipefail
pairs=("VintageSynth|Exitium Vintage Synth" "BSide|Exitium B-Side")
for pair in "${pairs[@]}"; do
  target=${pair%%|*}; name=${pair#*|}
  archs=$(lipo -archs "build/${target}_artefacts/Release/VST3/$name.vst3/Contents/MacOS/$name")
  echo "$name: $archs"
  [[ "$archs" == *x86_64* && "$archs" == *arm64* ]]
done
