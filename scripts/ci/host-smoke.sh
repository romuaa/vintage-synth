#!/usr/bin/env bash
# The zip-smoke job (release runs only): host_smoke against each plugin's bundle as unpacked from its zip
# (unpacked/<product name> <version>/<product name>.vst3), with the profile of the plugin (vintage for
# Exitium Vintage Synth, bside for Exitium B-Side). The host_smoke program is in smoke/ (an artifact of the
# build job). Runs under bash on every platform, Git Bash on Windows.
#
# Environment: VERSION, RUNNER_OS (macOS | Windows | Linux).
set -euo pipefail
# Absolute native paths on every platform (pwd -W gives C:/... in Git Bash).
if [[ "$RUNNER_OS" == Windows ]]; then root=$(pwd -W); else root=$(pwd); fi
[[ "$RUNNER_OS" == Windows ]] || chmod +x "$root/smoke/host_smoke"
for pair in "vintage|Exitium Vintage Synth" "bside|Exitium B-Side"; do
  profile=${pair%%|*}; name=${pair#*|}
  bundle="$root/unpacked/$name $VERSION/$name.vst3"
  test -d "$bundle"
  echo "=== $name ($profile profile): $bundle"
  if [[ "$RUNNER_OS" == Windows ]]; then
    "$root/smoke/host_smoke.exe" --profile "$profile" "$bundle"
  elif [[ "$RUNNER_OS" == Linux ]]; then
    xvfb-run -a "$root/smoke/host_smoke" --profile "$profile" "$bundle"
  else
    "$root/smoke/host_smoke" --profile "$profile" "$bundle"
  fi
done
