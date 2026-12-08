#!/usr/bin/env bash
# Release runs only (step "Release preconditions" of the plan job): the checks that must hold before
# anything is built (docs/architecture.md 10.2). Run from a checkout that has CMakeLists.txt, CHANGELOG.md
# and scripts/package-release.sh.
#
# Environment (all required):
#   TARGETS     the `targets` input; a release run needs `all`
#   GH_TOKEN    the workflow's read-only token (for `gh api`)
#   GITHUB_REPOSITORY, GITHUB_SHA, GITHUB_OUTPUT, GITHUB_STEP_SUMMARY  (set by GitHub Actions)
# Writes version=<x.y.z> to $GITHUB_OUTPUT.
set -euo pipefail
here=$(dirname "${BASH_SOURCE[0]}")
pkg="$here/../package-release.sh"
[[ "$TARGETS" == all ]] || { echo "a release run needs targets=all (got '$TARGETS')" >&2; exit 1; }
# The version is written once, in CMakeLists.txt.
version=$(sed -n 's/^project(VintageSynth VERSION \([0-9][0-9]*\.[0-9][0-9]*\.[0-9][0-9]*\).*/\1/p' CMakeLists.txt)
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "cannot read the version from CMakeLists.txt" >&2; exit 1; }
# A section for this version must exist in CHANGELOG.md (it becomes the release text).
bash "$pkg" changelog "$version" CHANGELOG.md > /dev/null
# SOURCE.txt promises a reachable source: stop a release of a private repository before any build.
bash "$pkg" repo-public
# A version that already has a PUBLISHED release is never released again. A draft is fine
# (it is replaced by the package job). Drafts may be invisible to this read-only token.
published=$(gh api "repos/$GITHUB_REPOSITORY/releases" --paginate --jq ".[] | select(.tag_name == \"v$version\" and (.draft | not)) | .html_url")
[[ -z "$published" ]] || { echo "v$version is already published: $published" >&2; exit 1; }
# An existing tag v<version> must point at this commit (the draft is created for it).
bash "$pkg" tag-check "$version" "$GITHUB_SHA"
echo "version=$version" >> "$GITHUB_OUTPUT"
echo "- release run for version \`$version\` (both plugins, six zips; draft release v$version)" >> "$GITHUB_STEP_SUMMARY"
