#!/usr/bin/env bash
# CI plan: the ONE place that maps the `targets` and `tests` inputs of .github/workflows/build.yml to what
# runs (the rows of the build matrix and which extra jobs run). Step "Select rows" of the plan job. The `if:`
# of every other job reads the outputs, so they cannot drift apart. scripts/preflight/docs-check.sh runs this
# script for every target and compares the result with the documented table.
#
# Environment (all required):
#   TARGETS  windows | linux-x64 | linux | no-macos | all
#   TESTS    full | smoke
#   RELEASE  true | false
#   GITHUB_OUTPUT, GITHUB_STEP_SUMMARY, GITHUB_SHA, GITHUB_REF_NAME  (set by GitHub Actions)
# Writes matrix, distros, sanitizers, windows_bundle, linux_bundle and tests to $GITHUB_OUTPUT and a summary
# to $GITHUB_STEP_SUMMARY. Needs jq. Exit 1 on an unknown value or on a release run with tests=smoke.
set -euo pipefail
# The test tier: full = every test, smoke = everything not tagged [slow]. A release needs full.
case "$TESTS" in
  full|smoke) ;;
  *) echo "unknown tests '$TESTS'" >&2; exit 1 ;;
esac
if [[ "$RELEASE" == true && "$TESTS" != full ]]; then
  echo "a release run needs tests=full (got '$TESTS')" >&2; exit 1
fi
# Rows of the build matrix (JSON):
#  macos-universal  macos-26 (Apple silicon, pinned, not -latest); ccache handles the
#                   multi-arch (-arch arm64 -arch x86_64) universal compile.
#  windows-x64      windows-2025 (VS 2026 image, pinned); sccache.
#  windows-arm64    windows-11-arm (VS 2026 image); no native ARM64 pluginval release yet;
#                   the VST3 SDK validator build on ARM64 is untested (set validator true to try).
#  linux-x64        ubuntu-22.04, the OLDEST image GitHub offers: the binary must not need a
#                   newer glibc than the oldest distributions we support; ccache.
#  linux-arm64      ubuntu-22.04-arm (same Ubuntu, glibc 2.35). No pluginval: v1.0.4 has no
#                   Linux ARM64 release asset.
MACOS='{"name":"macos-universal","os":"macos-26","cache":"ccache","pluginval":true,"validator":true}'
WIN_X64='{"name":"windows-x64","os":"windows-2025","msvc_arch":"x64","cache":"sccache","pluginval":true,"validator":true}'
WIN_ARM64='{"name":"windows-arm64","os":"windows-11-arm","msvc_arch":"arm64","cache":"sccache","pluginval":false,"validator":false}'
LIN_X64='{"name":"linux-x64","os":"ubuntu-22.04","cache":"ccache","pluginval":true,"validator":true,"arch_dir":"x86_64-linux"}'
LIN_ARM64='{"name":"linux-arm64","os":"ubuntu-22.04-arm","cache":"ccache","pluginval":false,"validator":true,"arch_dir":"aarch64-linux"}'
# target -> rows, and which extra jobs run. The bundle jobs need both of their inputs.
case "$TARGETS" in
  windows)   rows=("$WIN_X64" "$WIN_ARM64");                          distros=false sanitizers=false windows_bundle=true  linux_bundle=false ;;
  linux-x64) rows=("$LIN_X64");                                       distros=true  sanitizers=false windows_bundle=false linux_bundle=false ;;
  linux)     rows=("$LIN_X64" "$LIN_ARM64");                          distros=true  sanitizers=true  windows_bundle=false linux_bundle=true  ;;
  no-macos)  rows=("$WIN_X64" "$WIN_ARM64" "$LIN_X64" "$LIN_ARM64");  distros=true  sanitizers=true  windows_bundle=true  linux_bundle=true  ;;
  all)       rows=("$MACOS" "$WIN_X64" "$WIN_ARM64" "$LIN_X64" "$LIN_ARM64"); distros=true sanitizers=true windows_bundle=true linux_bundle=true ;;
  *) echo "unknown targets '$TARGETS'" >&2; exit 1 ;;
esac
matrix=$(printf '%s\n' "${rows[@]}" | jq -c -s '.')
{
  echo "matrix=$matrix"
  echo "distros=$distros"
  echo "sanitizers=$sanitizers"
  echo "windows_bundle=$windows_bundle"
  echo "linux_bundle=$linux_bundle"
  echo "tests=$TESTS"
} >> "$GITHUB_OUTPUT"
{
  echo "### CI run: targets = \`$TARGETS\`, tests = \`$TESTS\`"
  echo "- commit: \`$GITHUB_SHA\` (ref \`$GITHUB_REF_NAME\`)"
  if [[ "$TESTS" == full ]]; then
    echo "- test tier: **full** (every test; a green run on the branch tip is the merge confirmation)"
  else
    echo "- test tier: **smoke** (tests tagged slow are NOT run; this is not the merge confirmation)"
  fi
  echo "- build rows: $(echo "$matrix" | jq -r 'map(.name) | join(", ")')"
  echo "- distribution tests: $distros, sanitizers: $sanitizers, Windows bundle: $windows_bundle, Linux bundle: $linux_bundle"
} >> "$GITHUB_STEP_SUMMARY"
