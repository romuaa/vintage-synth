#!/usr/bin/env bash
# The package job, step "Draft release" (release runs only; the ONLY step with write access). Creates, or
# replaces, the DRAFT release v<version> with the six zips, SHA256SUMS.txt (seven assets) and the CHANGELOG
# section as its text. Nothing is published and no tag is created; a version that already has a published
# release is refused. Run from a full checkout with the pack job's `release/` folder downloaded.
#
# Environment: VERSION, GH_TOKEN (the workflow's write token), GITHUB_REPOSITORY, GITHUB_SHA, GITHUB_STEP_SUMMARY.
set -euo pipefail
here=$(dirname "${BASH_SOURCE[0]}")
pkg="$here/../package-release.sh"
tag="v$VERSION"
# The files must be the ones the pack job verified: six zips (three per plugin) and the checksum file.
[[ $(find release -maxdepth 1 -name '*.zip' | wc -l | tr -d ' ') -eq 6 ]] || { echo "expected six zips in release/" >&2; exit 1; }
bash "$pkg" sums release --check
# SOURCE.txt promises a reachable source: no draft for a private repository. The tag must be absent
# or point at this commit.
bash "$pkg" repo-public
bash "$pkg" tag-check "$VERSION" "$GITHUB_SHA"
# The release text: a fixed header (which zip is which plugin, B-Side a beta, unsigned, experimental ARM64
# builds) and the CHANGELOG section.
{ cat resources/release/RELEASE-NOTES-HEADER.md; bash "$pkg" changelog "$VERSION" CHANGELOG.md; } > release-notes.md
# Existing releases with this tag: a published one stops the run; a draft is replaced (deleted and
# created again, so its assets and target are exactly this run's).
gh api "repos/$GITHUB_REPOSITORY/releases" --paginate \
  --jq ".[] | select(.tag_name == \"$tag\") | \"\(.id) \(.draft)\"" > existing.txt
while read -r id draft; do
  [[ -n "$id" ]] || continue
  [[ "$draft" == true ]] || { echo "release $tag is already published; refusing to touch it" >&2; exit 1; }
done < existing.txt
while read -r id draft; do
  [[ -n "$id" ]] || continue
  # Read the state again right before deleting: a draft published in the meantime is never deleted.
  now=$(gh api "repos/$GITHUB_REPOSITORY/releases/$id" --jq .draft)
  [[ "$now" == true ]] || { echo "release $id of $tag is no longer a draft; refusing to delete it" >&2; exit 1; }
  echo "replacing the draft $id of $tag"
  gh api -X DELETE "repos/$GITHUB_REPOSITORY/releases/$id"
done < existing.txt
gh release create "$tag" release/*.zip release/SHA256SUMS.txt \
  --draft --target "$GITHUB_SHA" --title "Exitium Vintage Synth and Exitium B-Side $VERSION" --notes-file release-notes.md
echo "Draft release $tag created for commit $GITHUB_SHA. Publish it by hand when the owner gate is passed." >> "$GITHUB_STEP_SUMMARY"
