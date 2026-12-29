#!/usr/bin/env bash
# The linux-sanitizers job, step "Tests (ASan + UBSan)": the tier the run asked for (the plan job's `tests`),
# in parallel, under xvfb; host_smoke and host_smoke_bside are excluded (covered by the linux-x64 row).
# Run from the workspace root after the Build step. The ASan/UBSan options come from the job's `env:`.
#
#   sanitizer-tests.sh             every test of the selection
#   sanitizer-tests.sh <k> <n>     shard k of n (1-based): the tests at positions k, k+n, k+2n, ... of the
#                                  selection (T-31; the CI job runs two shards on two runners)
#
# Environment: TESTS (full | smoke; needs.plan.outputs.tests), VS_TEST_JOBS (optional, see scripts/test-jobs.sh).
#
# Shard mode hands ctest the test NUMBERS of the unfiltered list (-I, with no other filter): names with any
# characters need no escaping, and -I together with a filter would count in the filtered list instead.
# (--tests-from-file would need CMake 3.29, above the project's minimum 3.28.) Before the run, the list
# ctest would run for those numbers is compared with the shard's names.
set -euo pipefail
usage() { echo "usage: sanitizer-tests.sh [<k> <n>]   (integers, 1 <= k <= n)" >&2; exit 2; }
if [[ $# -ne 0 ]]; then
  [[ $# -eq 2 && $1 =~ ^[1-9][0-9]{0,3}$ && $2 =~ ^[1-9][0-9]{0,3}$ ]] || usage
  [[ $1 -le $2 ]] || usage
fi
here=$(dirname "${BASH_SOURCE[0]}")
bash "$here/../check-tiers.sh" build
jobs=$(bash "$here/../test-jobs.sh")
tier_args=()
[[ "$TESTS" == smoke ]] && tier_args=(-LE slow)
filters=(${tier_args[@]+"${tier_args[@]}"} -E '^(host_smoke|host_smoke_bside)$')
echo "test run: tier=$TESTS jobs=$jobs"
if [[ $# -eq 0 ]]; then
  xvfb-run -a ctest --test-dir build --output-on-failure --parallel "$jobs" "${filters[@]}"
  exit
fi

tmp=$(mktemp -d "${TMPDIR:-/tmp}/vs-shard.XXXXXX")
trap 'rm -rf "${tmp:?}"' EXIT
ctest --test-dir build -N "${filters[@]}" > "$tmp/selection"
ctest --test-dir build -N > "$tmp/full"
bash "$here/shard-select.sh" 1 1 "$tmp/selection" "$tmp/full" > "$tmp/whole"
bash "$here/shard-select.sh" "$1" "$2" "$tmp/selection" "$tmp/full" > "$tmp/shard"
total=$(($(wc -l < "$tmp/whole")))
mine=$(($(wc -l < "$tmp/shard")))
echo "shard $1 of $2: runs $mine of the $total tests of the selection"
if [[ $mine -eq 0 ]]; then
  echo "sanitizer-tests.sh: shard $1 of $2 has no test to run" >&2
  exit 1
fi
# -I takes "start,end,stride,number,...": the lowest number as a range of one, then the others.
numbers=$(cut -f1 "$tmp/shard" | sort -n)
first=${numbers%%$'\n'*}
spec="$first,$first,1"
if [[ $mine -gt 1 ]]; then spec="$spec,$(printf '%s\n' "$numbers" | sed 1d | paste -s -d, -)"; fi
ctest --test-dir build -N -I "$spec" | tr -d '\r' | sed -n 's/^ *Test *#[0-9]*: //p' | LC_ALL=C sort > "$tmp/will-run"
cut -f2- "$tmp/shard" | LC_ALL=C sort > "$tmp/wanted"
if ! cmp -s "$tmp/wanted" "$tmp/will-run"; then
  echo "sanitizer-tests.sh: ctest -I would not run exactly the shard's tests:" >&2
  diff "$tmp/wanted" "$tmp/will-run" | head -n 20 >&2 || true
  exit 1
fi
xvfb-run -a ctest --test-dir build --output-on-failure --parallel "$jobs" -I "$spec"
