#!/usr/bin/env bash
# The pack job, step "Verify every zip, self-test the verifier, write the checksums" (release runs only): each
# zip in release/ is verified from the zip alone, the verifier is self-tested on each plugin's macOS zip,
# release/SHA256SUMS.txt is written and checked, and the sums go to the run summary.
#
# Environment: VERSION, GITHUB_SHA, GITHUB_STEP_SUMMARY.
set -euo pipefail
here=$(dirname "${BASH_SOURCE[0]}")
pkg="$here/../package-release.sh"
for z in release/*.zip; do bash "$pkg" verify --license LICENSE "$z"; done
# The self-test of each plugin, on its macOS zip (it rebuilds bad zips of that product's identity).
bash "$pkg" selftest "release/Exitium-Vintage-Synth-$VERSION-macOS.zip"
bash "$pkg" selftest "release/Exitium-B-Side-$VERSION-macOS.zip"
bash "$pkg" sums release
bash "$pkg" sums release --check
{
  echo "### Release zips for \`$VERSION\` (commit \`$GITHUB_SHA\`)"
  echo '```'
  cat release/SHA256SUMS.txt
  echo '```'
} >> "$GITHUB_STEP_SUMMARY"
