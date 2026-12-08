#!/usr/bin/env bash
# The two ctest tiers of a build-job row (docs/architecture.md 7.1), run in parallel (scripts/test-jobs.sh), from
# the build tree `build`. Under xvfb on Linux (host_smoke needs a display).
#
#   run-tests.sh smoke   first the tier marks check (scripts/check-tiers.sh), then every test not tagged
#                        slow (`ctest -LE slow`); includes host_smoke, host_smoke_bside and the VST3 validator
#                        tests (VS_VST3_VALIDATOR is set by the Configure step)
#   run-tests.sh slow    the slow tests (`ctest -L slow`); together with the smoke tier exactly the full tier
#
# The workflow calls `slow` only with tests=full (the docs check pins that condition).
# Environment: RUNNER_OS (set by GitHub Actions), VS_TEST_JOBS (optional, see scripts/test-jobs.sh).
set -euo pipefail
here=$(dirname "${BASH_SOURCE[0]}")
case "${1:-}" in
  smoke) bash "$here/../check-tiers.sh" build; tier="smoke"; label=(-LE slow) ;;
  slow)  tier="full (slow tests)"; label=(-L slow) ;;
  *) echo "usage: run-tests.sh smoke|slow" >&2; exit 2 ;;
esac
jobs=$(bash "$here/../test-jobs.sh")
echo "test run: tier=$tier jobs=$jobs"
if [[ "$RUNNER_OS" == "Linux" ]]; then
  xvfb-run -a ctest --test-dir build --output-on-failure --parallel "$jobs" "${label[@]}"
else
  ctest --test-dir build --output-on-failure --parallel "$jobs" "${label[@]}"
fi
