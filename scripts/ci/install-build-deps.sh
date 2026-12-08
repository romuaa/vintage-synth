#!/usr/bin/env bash
# Installs the Linux build dependencies on a GitHub runner (Ubuntu; needs sudo).
#
#   install-build-deps.sh               the build job's Linux rows: every package of
#                                       scripts/linux-check/packages.txt (JUCE's Linux build dependencies, minus
#                                       webkit: JUCE_WEB_BROWSER=0; libcurl is only for pluginval, JUCE_USE_CURL=0)
#   install-build-deps.sh --sanitizer   the linux-sanitizers job: the same list without libcurl4-openssl-dev,
#                                       plus clang
#
# packages.txt is the one list; the local Linux container check (scripts/linux-check.sh) installs the same file.
set -euo pipefail
list="$(dirname "${BASH_SOURCE[0]}")/../linux-check/packages.txt"
mode=${1:-build}
case "$mode" in
  build|--sanitizer) ;;
  *) echo "usage: install-build-deps.sh [--sanitizer]" >&2; exit 2 ;;
esac
# Parsed exactly as the Dockerfile of the local container does (grep -v '^#', then word splitting).
# shellcheck disable=SC2207
all=($(grep -v '^#' "$list" || true))
pkgs=()
for p in ${all[@]+"${all[@]}"}; do
  [[ "$mode" == --sanitizer && "$p" == libcurl4-openssl-dev ]] && continue
  pkgs+=("$p")
done
if [[ "$mode" == --sanitizer ]]; then pkgs+=(clang); fi
sudo apt-get update
sudo apt-get install -y --no-install-recommends "${pkgs[@]}"
