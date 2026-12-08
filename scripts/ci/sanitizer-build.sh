#!/usr/bin/env bash
# The linux-sanitizers job, step "Build": only the test binaries (the plugin bundles and host_smoke are covered
# by the linux-x64 row). The list of test targets, the check that every required one exists and the per-target
# test count printed before ctest are scripts/sanitize-targets.sh, the same file scripts/preflight.sh and the
# Linux container check use. Run from the workspace root after the Configure step (build tree `build`).
set -euo pipefail
# shellcheck source=scripts/sanitize-targets.sh
. "$(dirname "${BASH_SOURCE[0]}")/../sanitize-targets.sh"
san_select build
cmake --build build --parallel --target "${SAN_TARGETS[@]}"
san_report build
