#!/usr/bin/env bash
# The windows-bundle and linux-bundle jobs: merge the two architectures of each plugin into one .vst3 bundle.
# Inputs (downloaded artifacts, in the current directory): vintage-x64/, vintage-arm64/, bside-x64/, bside-arm64/
# (each holds the bundle's contents). Output: merged-vintage/<bundle>/ and merged-bside/<bundle>/.
#
#   merge-bundles.sh windows    Contents/x86_64-win   + Contents/arm64-win
#   merge-bundles.sh linux      Contents/x86_64-linux + Contents/aarch64-linux (each must hold a .so)
#
# Environment (workflow-level `env:` of build.yml): BUNDLE_VINTAGE, BUNDLE_BSIDE.
set -euo pipefail
platform=${1:?usage: merge-bundles.sh windows|linux}
case "$platform" in
  windows) arm_dir=arm64-win ;;
  linux)   arm_dir=aarch64-linux ;;
  *) echo "unknown platform '$platform'" >&2; exit 2 ;;
esac
pairs=("vintage|$BUNDLE_VINTAGE" "bside|$BUNDLE_BSIDE")
for pair in "${pairs[@]}"; do
  plugin=${pair%%|*}; bundle=${pair#*|}
  mkdir -p "merged-$plugin/$bundle"
  cp -R "$plugin-x64/." "merged-$plugin/$bundle/"
  cp -R "$plugin-arm64/Contents/$arm_dir" "merged-$plugin/$bundle/Contents/"
  ls -R "merged-$plugin/$bundle/Contents" | sed -n '1,40p'
  if [[ "$platform" == windows ]]; then
    test -d "merged-$plugin/$bundle/Contents/x86_64-win" && test -d "merged-$plugin/$bundle/Contents/arm64-win"
  else
    test -n "$(ls "merged-$plugin/$bundle"/Contents/x86_64-linux/*.so)" && test -n "$(ls "merged-$plugin/$bundle"/Contents/aarch64-linux/*.so)"
  fi
done
