#!/usr/bin/env bash
# The Steinberg VST3 validator on a runner (steps "VST3 validator (build)" and "(locate)" of the build job).
# Built from the pinned SDK commit (shallow clone, only the four submodules the validator needs, no VSTGUI,
# no examples). The built binary is cached by the workflow (SDK SHA + runner image), so the build is paid once.
#
#   vst3-validator.sh build <compiler cache>   build it into vst3-validator/ (the workflow skips this on a
#                                              cache hit); <compiler cache> = ccache | sccache (matrix.cache)
#   vst3-validator.sh locate                   runs on cache hits too: exports VS_VST3_VALIDATOR (the absolute
#                                              native path of the binary) to $GITHUB_ENV for the Configure step
#
# Environment: VST3_SDK_SHA (build), RUNNER_OS, GITHUB_ENV (locate). Needs bash, git, cmake, ninja.
set -euo pipefail

build() {
  local cache=$1
  git init -q vst3sdk/src
  git -C vst3sdk/src remote add origin https://github.com/steinbergmedia/vst3sdk.git
  git -C vst3sdk/src fetch -q --depth 1 origin "$VST3_SDK_SHA"
  git -C vst3sdk/src checkout -q --detach FETCH_HEAD
  [[ "$(git -C vst3sdk/src rev-parse HEAD)" == "$VST3_SDK_SHA" ]]
  git -C vst3sdk/src submodule update -q --init --depth 1 base cmake pluginterfaces public.sdk
  local extra=()
  if [[ "$RUNNER_OS" == "macOS" ]]; then
    extra+=(-DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0)
  elif [[ "$RUNNER_OS" == "Windows" ]]; then
    extra+=(-DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl)
  fi
  cmake -S vst3sdk/src -B vst3sdk/build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DSMTG_ENABLE_VSTGUI_SUPPORT=OFF -DSMTG_ENABLE_VST3_PLUGIN_EXAMPLES=OFF \
    -DSMTG_ENABLE_VST3_HOSTING_EXAMPLES=OFF -DSMTG_ADD_VST3_UTILITIES=OFF \
    -DCMAKE_C_COMPILER_LAUNCHER="$cache" -DCMAKE_CXX_COMPILER_LAUNCHER="$cache" \
    ${extra[@]+"${extra[@]}"}
  cmake --build vst3sdk/build --target validator --parallel
  local exe
  exe=$(/usr/bin/find vst3sdk/build -type f \( -name validator -o -name validator.exe \) | head -n 1)
  echo "validator built at: $exe"
  test -n "$exe"
  mkdir -p vst3-validator
  cp "$exe" vst3-validator/
}

locate_validator() {
  local exe root
  exe=$(/usr/bin/find vst3-validator -type f \( -name validator -o -name validator.exe \) | head -n 1)
  test -n "$exe"
  if [[ "$RUNNER_OS" == "Windows" ]]; then root=$(pwd -W); else root=$(pwd); fi
  echo "VS_VST3_VALIDATOR=$root/$exe" >> "$GITHUB_ENV"
}

case "${1:-}" in
  build)  build "${2:?usage: vst3-validator.sh build <compiler cache>}" ;;
  locate) locate_validator ;;
  *) echo "usage: vst3-validator.sh build <compiler cache> | locate" >&2; exit 2 ;;
esac
