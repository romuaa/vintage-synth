#!/usr/bin/env bash
# The linux-sanitizers job, step "Tests (ASan + UBSan)": the tier the run asked for (the plan job's `tests`),
# in parallel, under xvfb; host_smoke and host_smoke_bside are excluded (covered by the linux-x64 row).
# Run from the workspace root after the Build step. The ASan/UBSan options come from the job's `env:`.
#
# Environment: TESTS (full | smoke; needs.plan.outputs.tests), VS_TEST_JOBS (optional, see scripts/test-jobs.sh).
set -euo pipefail
here=$(dirname "${BASH_SOURCE[0]}")
bash "$here/../check-tiers.sh" build
jobs=$(bash "$here/../test-jobs.sh")
tier_args=()
[[ "$TESTS" == smoke ]] && tier_args=(-LE slow)
echo "test run: tier=$TESTS jobs=$jobs"
xvfb-run -a ctest --test-dir build --output-on-failure --parallel "$jobs" ${tier_args[@]+"${tier_args[@]}"} -E '^(host_smoke|host_smoke_bside)$'
