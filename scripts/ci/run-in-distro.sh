#!/usr/bin/env bash
# The linux-distros job, step "Validate in <image>": run scripts/linux-check/distro-check.sh inside a container of
# one distribution, with the working directory mounted at /w, on the two bundles of the linux-x64 row
# (downloaded into the working directory) and the pluginval of the previous step. Prints the exit code and
# the time taken, and exits with the container's exit code.
#
# Environment (all required):
#   DISTRO_NAME  the matrix entry's name (for the message)
#   IMAGE        container image, e.g. ubuntu:22.04
#   PM           package manager: apt | dnf | pacman | none
#   EXPECT       pass | fail (fail = the negative test: the plugin must be refused)
#   PKGS         the runtime packages to install, one space-separated string (empty for PM=none)
#   BUNDLE_VINTAGE, BUNDLE_BSIDE  (workflow-level `env:` of build.yml)
set -euo pipefail
start=$(date +%s)
docker pull -q "$IMAGE" >/dev/null
rc=0
bundles=("/w/$BUNDLE_VINTAGE" "/w/$BUNDLE_BSIDE")
docker run --rm -v "$PWD":/w -w /w "$IMAGE" \
  sh /w/scripts/linux-check/distro-check.sh "$PM" "$EXPECT" "$PKGS" \
  "${bundles[@]}" || rc=$?
echo "distribution $DISTRO_NAME: exit $rc after $(( $(date +%s) - start ))s"
exit $rc
