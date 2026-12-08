#!/usr/bin/env bash
# The zip-smoke job on macOS and Linux: unpack both zips of the platform (release/<prefix>-<version>-<zip>.zip),
# each into its own top-level folder of unpacked/. (Windows: unpack-zips.ps1.)
#
# Environment: VERSION, ZIP (macOS | Windows | Linux), RUNNER_OS.
set -euo pipefail
for prefix in Exitium-Vintage-Synth Exitium-B-Side; do
  if [[ "$RUNNER_OS" == macOS ]]; then
    ditto -x -k "release/$prefix-$VERSION-$ZIP.zip" unpacked
  else
    unzip -q "release/$prefix-$VERSION-$ZIP.zip" -d unpacked
  fi
done
