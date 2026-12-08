#!/usr/bin/env bash
# The pack job, step "Pack" (release runs only): the six release zips, three per plugin, from the validated
# bundles in in/<product>/<platform>/<bundle>; written to release/. Runs on macOS (the macOS zips need ditto,
# lipo and codesign). The work is scripts/package-release.sh.
#
# Environment: VERSION, BUNDLE_VINTAGE, BUNDLE_BSIDE, GITHUB_SHA, GITHUB_SERVER_URL, GITHUB_REPOSITORY.
set -euo pipefail
here=$(dirname "${BASH_SOURCE[0]}")
for pair in "vintage|$BUNDLE_VINTAGE" "bside|$BUNDLE_BSIDE"; do
  product=${pair%%|*}; bundle=${pair#*|}
  for plat in macos windows linux; do
    bash "$here/../package-release.sh" pack --product "$product" --platform "$plat" --bundle "in/$product/$plat/$bundle" \
      --version "$VERSION" --commit "$GITHUB_SHA" --out release \
      --repository-url "$GITHUB_SERVER_URL/$GITHUB_REPOSITORY"
  done
done
ls -l release
# Three zips per plugin, nothing else.
[[ $(find release -maxdepth 1 -name '*.zip' | wc -l | tr -d ' ') -eq 6 ]] || { echo "expected six zips in release/" >&2; exit 1; }
