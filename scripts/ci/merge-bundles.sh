#!/usr/bin/env bash
# The windows-bundle and linux-bundle jobs: merge the two architectures of each plugin into one .vst3 bundle.
# Inputs (downloaded artifacts, in the current directory): vintage-x64/, vintage-arm64/, bside-x64/, bside-arm64/
# (each holds the bundle's contents). Output: merged-vintage/<bundle>/ and merged-bside/<bundle>/.
#
#   merge-bundles.sh windows    Contents/x86_64-win   + Contents/arm64-win
#   merge-bundles.sh linux      Contents/x86_64-linux + Contents/aarch64-linux (each must hold a .so)
#
# Fails (exit 1), naming the plugin and the folder, when either architecture folder of either plugin is missing
# after the merge (linux: or holds no .so). Self-test: scripts/preflight/test-merge-bundles.sh.
#
# Environment (workflow-level `env:` of build.yml): BUNDLE_VINTAGE, BUNDLE_BSIDE.
set -euo pipefail
platform=${1:?usage: merge-bundles.sh windows|linux}
case "$platform" in
  windows) x64_dir=x86_64-win   arm_dir=arm64-win ;;
  linux)   x64_dir=x86_64-linux arm_dir=aarch64-linux ;;
  *) echo "unknown platform '$platform'" >&2; exit 2 ;;
esac
pairs=("vintage|$BUNDLE_VINTAGE" "bside|$BUNDLE_BSIDE")
failed=0
# Every plugin and both of its folders are checked, each with its own `if`: under `set -e` a failing
# first test of `a && b` does not stop the script (T-19).
for pair in "${pairs[@]}"; do
  plugin=${pair%%|*}; bundle=${pair#*|}
  contents="merged-$plugin/$bundle/Contents"
  mkdir -p "$contents"
  # A missing input folder is not copied; the check below names it.
  if [[ -d "$plugin-x64" ]]; then cp -R "$plugin-x64/." "merged-$plugin/$bundle/"; fi
  if [[ -d "$plugin-arm64/Contents/$arm_dir" ]]; then cp -R "$plugin-arm64/Contents/$arm_dir" "$contents/"; fi
  ls -R "$contents" | sed -n '1,40p'
  for dir in "$x64_dir" "$arm_dir"; do
    if [[ ! -d "$contents/$dir" ]]; then
      echo "merge-bundles: $plugin: the folder Contents/$dir is missing from $bundle" >&2
      failed=1
    elif [[ "$platform" == linux ]]; then
      libs=("$contents/$dir"/*.so)   # no match leaves the pattern itself, which is not a file
      if [[ ! -f "${libs[0]}" ]]; then
        echo "merge-bundles: $plugin: the folder Contents/$dir of $bundle holds no .so" >&2
        failed=1
      fi
    fi
  done
done
exit "$failed"
