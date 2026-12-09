#!/bin/sh
# Self-test of the decision logic of pluginval-run.sh (--classify, --classify-first and the two-attempt
# sequence through --selftest-attempts) on canned outputs in pluginval-samples/. Runs no pluginval and no gdb. Part of `scripts/preflight.sh --only docs`.
# Delete together with pluginval-run.sh.
here=$(cd "$(dirname "$0")" && pwd)
run="$here/pluginval-run.sh"
samples="$here/pluginval-samples"
fails=0

# expect <sample> <0|1> <text the verdict line must contain>
expect() {
  out=$(sh "$run" --classify "$samples/$1" 2>&1); rc=$?
  if [ "$rc" = "$2" ] && printf '%s\n' "$out" | grep -q "$3"; then
    echo "ok   $1 -> exit $rc"
  else
    echo "FAIL $1: expected exit $2 with '$3', got exit $rc:"; echo "$out"; fails=$((fails + 1))
  fi
}

expect clean-pass.txt                  0 'PASS'
expect known-crash-before-success.txt  0 'ACCEPTED KNOWN CRASH'
expect known-crash-after-success.txt   0 'ACCEPTED KNOWN CRASH'
expect exit-nonzero.txt                1 'exited with code 1'
expect test-failure.txt                1 'reported a failure'
expect known-crash-after-failure.txt   1 'reported a failure'
expect crash-in-test.txt               1 'while a test was running'
expect crash-other-backtrace.txt       1 'another frame #0'
expect crash-exitium-frame.txt         1 'mentions Exitium'
expect other-signal.txt                1 'unexpected signal'

# expect_first <sample> <0|1|3> <text>: the first-attempt rules (exit 3 = retry).
expect_first() {
  out=$(sh "$run" --classify-first "$samples/$1" 2>&1); rc=$?
  if [ "$rc" = "$2" ] && printf '%s\n' "$out" | grep -q "$3"; then
    echo "ok   first attempt $1 -> exit $rc"
  else
    echo "FAIL first attempt $1: expected exit $2 with '$3', got exit $rc:"; echo "$out"; fails=$((fails + 1))
  fi
}

# expect_seq <exit> <text the output must contain> <sample 1> <sample 2> [<text the output must NOT contain>]
expect_seq() {
  want=$1; text=$2; a=$3; b=$4; never=${5:-}
  out=$(sh "$run" --selftest-attempts "$samples/$a" "$samples/$b" 2>&1); rc=$?
  starts=$(printf '%s\n' "$out" | grep -c 'starting attempt 2 of 2')
  if [ "$rc" = "$want" ] && printf '%s\n' "$out" | grep -q "$text" \
     && { [ -z "$never" ] || ! printf '%s\n' "$out" | grep -q "$never"; }; then
    echo "ok   sequence $a then $b -> exit $rc ($starts retry)"
  else
    echo "FAIL sequence $a then $b: expected exit $want with '$text', got exit $rc:"; echo "$out" | tail -n 8; fails=$((fails + 1))
  fi
}

# First attempt: only the exact mid-run signature asks for a retry; the final rules never do.
expect_first midrun-known-crash.txt    3 'KNOWN HOST CRASH MID-RUN.*after .pluginval / Open plugin (cold).*retrying the whole validation call once'
expect_first midrun-other-frame0.txt   1 'while a test was running'
expect_first midrun-other-frame1.txt   1 'while a test was running'
expect_first midrun-exitium-frame.txt  1 'while a test was running'
expect_first midrun-after-failure.txt  1 'reported a failure'
expect_first midrun-no-backtrace.txt   1 'while a test was running'
expect_first midrun-other-signal.txt   1 'unexpected signal'
expect_first crash-other-backtrace.txt 1 'another frame #0'
expect_first known-crash-after-success.txt 0 'ACCEPTED KNOWN CRASH'
expect_first clean-pass.txt            0 'PASS'
expect midrun-known-crash.txt          1 'while a test was running'

# The whole call: attempt 1, then (only on exit 3) attempt 2, judged by the final rules.
expect_seq 0 'PASS - pluginval exited 0 with SUCCESS (reached on the second attempt)' midrun-known-crash.txt clean-pass.txt
expect_seq 0 'ACCEPTED KNOWN CRASH.*(reached on the second attempt)' midrun-known-crash.txt known-crash-after-success.txt
expect_seq 1 'FAIL - SIGSEGV while a test was running.*(reached on the second attempt)' midrun-known-crash.txt midrun-known-crash.txt
expect_seq 1 'FAIL - pluginval reported a failure.*(reached on the second attempt)' midrun-known-crash.txt test-failure.txt
expect_seq 1 'while a test was running' midrun-other-frame0.txt clean-pass.txt 'starting attempt 2'
expect_seq 1 'while a test was running' midrun-other-frame1.txt clean-pass.txt 'starting attempt 2'
expect_seq 1 'while a test was running' midrun-exitium-frame.txt clean-pass.txt 'starting attempt 2'
expect_seq 1 'reported a failure' midrun-after-failure.txt clean-pass.txt 'starting attempt 2'
expect_seq 1 'while a test was running' midrun-no-backtrace.txt clean-pass.txt 'starting attempt 2'
expect_seq 1 'unexpected signal' midrun-other-signal.txt clean-pass.txt 'starting attempt 2'
expect_seq 1 'exited with code 1' exit-nonzero.txt clean-pass.txt 'starting attempt 2'
expect_seq 0 'PASS' clean-pass.txt exit-nonzero.txt 'starting attempt 2'
expect_seq 0 'ACCEPTED KNOWN CRASH' known-crash-after-success.txt clean-pass.txt 'starting attempt 2'

# GitHub Actions annotation only for an accepted crash, only inside Actions.
if GITHUB_ACTIONS=true sh "$run" --classify "$samples/known-crash-after-success.txt" | grep -q '^::warning::known pluginval 1.0.4 teardown crash'; then
  echo "ok   warning annotation"
else
  echo "FAIL warning annotation missing"; fails=$((fails + 1))
fi

# The retry notice is an annotation too, only inside Actions.
if GITHUB_ACTIONS=true sh "$run" --classify-first "$samples/midrun-known-crash.txt" | grep -q '^::warning::known pluginval 1.0.4 crash in the middle of a run'; then
  echo "ok   retry annotation"
else
  echo "FAIL retry annotation missing"; fails=$((fails + 1))
fi

# A missing file, an empty file and a gdb-less output must not pass.
: >"${TMPDIR:-/tmp}/pv-empty.$$"
_=$(sh "$run" --classify "${TMPDIR:-/tmp}/pv-empty.$$" 2>&1); rc=$?
rm -f "${TMPDIR:-/tmp}/pv-empty.$$"
if [ "$rc" = 1 ]; then echo "ok   empty output -> exit 1"; else echo "FAIL empty output passed"; fails=$((fails + 1)); fi

if [ "$fails" -eq 0 ]; then echo "pluginval-run self-test: all passed"; exit 0; fi
echo "pluginval-run self-test: $fails failed"; exit 1
