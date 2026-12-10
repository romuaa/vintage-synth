#!/usr/bin/env bash
# pluginval on a runner: download the pinned release, verify its SHA-256, unpack it into the current
# directory and (unless --fetch-only) validate both plugin bundles of the build tree at strictness 10.
#
#   pluginval.sh [--fetch-only] <macOS|Windows|Linux>     (use $RUNNER_OS)
#
# Environment (workflow-level `env:` of build.yml): PLUGINVAL_VERSION, PLUGINVAL_SHA256_<MACOS|WINDOWS|LINUX>,
# BUNDLE_VINTAGE, BUNDLE_BSIDE. Bundles are read from build/<CMake target>_artefacts/Release/VST3/<bundle>.
#
# Linux runs pluginval through scripts/linux-check/pluginval-run.sh under xvfb: pluginval 1.0.4 crashes at
# teardown in about 6 to 7 % of runs (JUCE 8.0.3 use-after-free, fixed upstream in JUCE 04e167d646); the
# wrapper runs it under gdb and accepts that one signature only. Delete it when a pluginval Linux build with
# JUCE 9.0.2 or newer runs on glibc 2.35.
# TODO: enable editor tests when the custom editor (M7) is merged and a display is available on the runner.
set -euo pipefail

fetch_only=0
if [[ "${1:-}" == --fetch-only ]]; then fetch_only=1; shift; fi
os=${1:?usage: pluginval.sh [--fetch-only] macOS|Windows|Linux}

case "$os" in
  macOS)   asset=pluginval_macOS.zip;   sha=$PLUGINVAL_SHA256_MACOS;   sum=(shasum -a 256) ;;
  Windows) asset=pluginval_Windows.zip; sha=$PLUGINVAL_SHA256_WINDOWS; sum=(sha256sum) ;;
  Linux)   asset=pluginval_Linux.zip;   sha=$PLUGINVAL_SHA256_LINUX;   sum=(sha256sum) ;;
  *) echo "unknown OS '$os'" >&2; exit 2 ;;
esac

curl -fsSL -o pv.zip "https://github.com/Tracktion/pluginval/releases/download/${PLUGINVAL_VERSION}/$asset"
echo "$sha  pv.zip" | "${sum[@]}" -c -
# Windows unpacks with PowerShell: the runner image of 2026-12-07 has no unzip in Git Bash any more (CI run
# 48565959590: "unzip: command not found"); PowerShell is what the workflow's own pwsh steps already need.
if [[ "$os" == Windows ]]; then
  pwsh -NoProfile -NonInteractive -Command '$ErrorActionPreference = "Stop"; Expand-Archive -LiteralPath pv.zip -DestinationPath . -Force'
  [[ -f pluginval.exe ]] || { echo "pluginval.exe is missing after unpacking pv.zip" >&2; exit 1; }
else
  unzip -q pv.zip
fi
if [[ "$os" == Linux ]]; then chmod +x pluginval; fi
if [[ $fetch_only -eq 1 ]]; then exit 0; fi

if [[ "$os" == Linux ]]; then command -v gdb >/dev/null || sudo apt-get install -y -qq gdb; fi
pairs=("VintageSynth|$BUNDLE_VINTAGE" "BSide|$BUNDLE_BSIDE")
for pair in "${pairs[@]}"; do
  bundle="build/${pair%%|*}_artefacts/Release/VST3/${pair#*|}"
  case "$os" in
    macOS)   pluginval.app/Contents/MacOS/pluginval --strictness-level 10 --validate-in-process --skip-gui-tests "$bundle" ;;
    Windows) ./pluginval.exe --strictness-level 10 --validate-in-process --skip-gui-tests "$bundle" ;;
    Linux)   xvfb-run -a sh scripts/linux-check/pluginval-run.sh ./pluginval --strictness-level 10 --validate-in-process \
               --skip-gui-tests "$bundle" ;;
  esac
done
