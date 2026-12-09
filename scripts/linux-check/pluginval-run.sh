#!/bin/sh
# Runs pluginval (Linux x86_64) under gdb and accepts ONE known crash. Temporary workaround.
#
#   pluginval-run.sh <pluginval> <pluginval arguments...> <bundle>   run it; exit 0 = validation passed
#   pluginval-run.sh --classify <captured-output-file>                decide on a captured output only (final rules)
#   pluginval-run.sh --classify-first <captured-output-file>          same, as the FIRST attempt: exit 3 = retry
#   pluginval-run.sh --selftest-attempts <file1> <file2>              self-test only: the attempts' outputs are the
#                                                                     files (no pluginval, no gdb)
#
# Why: pluginval 1.0.4 (the newest Linux build that runs on our glibc 2.35 floor) is built with JUCE
# 8.0.3, whose VST3 host code has a use-after-free during shutdown: the main thread's dispatch loop
# calls an fd callback that still points into an event-handler map of an already unloaded plugin
# (fixed upstream in JUCE commit 04e167d646, "VST3 Host: Fix an occasional crash when removing
# callbacks from the message loop during shutdown"). About 6 to 7 % of runs end with SIGSEGV (exit 139)
# after every test has completed, sometimes before and sometimes after the final "SUCCESS" line.
# With two plugins and eight environments per CI run, most runs would fail on this by chance.
#
# What it accepts: a SIGSEGV is accepted ONLY on the exact signature (see classify below):
# no failure marker in the output, every started test completed and the last one is the final test of
# the run, backtrace frame #0 is the IEventHandler map operator[] called from frame #1
# RunLoop::Impl::registerEventHandler, and no frame names our plugin. Everything else fails: a test
# failure, any other signal, a crash during a test, another backtrace, gdb missing (this script never
# runs pluginval without gdb).
#
# Exit status under gdb: in batch mode gdb itself exits 0 or 1 and loses the program's exit code. So
# after `run` we make gdb print `PV_EXITCODE=<n>` with `printf "%d", $_exitcode` ($_exitcode is set
# only when the program exited; after a signal it is void, the printf errors and prints nothing). The
# verdict reads that line, and for a normal exit also requires the "SUCCESS" line of pluginval.
# A signal is read from gdb's "received signal SIG..." stop message and the `bt 12` that follows.
#
# The retry (T-11): the same crash also comes in the MIDDLE of a run (three times by 2026-12-09, always between
# "Open plugin (cold)" and "Open plugin (warm)", the same two top frames, our plugin not in the backtrace).
# When the first attempt ends in SIGSEGV with started and completed tests differing (or the last completed test
# not the final one), frame #0 and #1 as above, no frame naming our plugin, no failure marker and a backtrace,
# the whole call runs once more from the start. The second attempt is judged by the rules above alone: a second
# mid-run crash, even on the same signature, fails. Nothing else is retried (another signal, other frames, a
# frame of ours, a failure marker, no backtrace, a timeout). A crash during a test is never a pass.
# --selftest-attempts exists for the self-test only; no workflow or script passes it, and without that first
# argument the real tool is always run under gdb.
#
# DELETE this script, its self-test (pluginval-run-selftest.sh), the samples and the wrapper calls in
# scripts/ci/pluginval.sh and distro-check.sh when a pluginval Linux build with JUCE 9.0.2 or newer exists that runs
# on glibc 2.35 (this removes the retry as well). Record: docs/engineering-notes.md "pluginval 1.0.4 crashes at teardown".
#
# POSIX sh: it also runs inside minimal distribution containers (distro-check.sh).

# The last test pluginval runs at strictness 10. Hard-coded on purpose (checked together with "every
# started test completed"); if a pluginval upgrade adds a later test, the crash is rejected, not accepted.
FINAL_TEST="Fuzz parameters"

warn_gha() { [ -n "${GITHUB_ACTIONS:-}" ] && echo "::warning::$1"; return 0; }

# attempt_note is " (reached on the second attempt)" while the second attempt is being judged.
attempt_note=""

reject() { echo "PLUGINVAL VERDICT: FAIL - $1$attempt_note"; return 1; }

# classify <file> [first]: prints the verdict; 0 = validation passed (possibly with the accepted crash).
# With "first" a mid-run crash on the known signature returns 3 (retry); otherwise it fails as before.
classify() {
  f=$1
  first=${2:-}
  [ -r "$f" ] || { echo "PLUGINVAL VERDICT: FAIL - cannot read $f"; return 1; }
  # Strip carriage returns once, work on the copy.
  txt=$(mktemp "${TMPDIR:-/tmp}/pvc.XXXXXX") || return 1
  tr -d '\r' <"$f" >"$txt"

  if grep -Eq '!!! Test|FAILED|FAILURE|\*\*\* FAILED' "$txt"; then
    rm -f "$txt"; reject "pluginval reported a failure"; return 1
  fi

  sig=$(grep -E 'received signal|terminated with signal' "$txt" | head -n 1)
  code=$(sed -n 's/^PV_EXITCODE=\([0-9][0-9]*\)$/\1/p' "$txt" | tail -n 1)

  if [ -z "$sig" ]; then
    if [ -z "$code" ]; then
      rm -f "$txt"; reject "no exit status and no signal in the output (did gdb run pluginval?)"; return 1
    fi
    if [ "$code" != 0 ]; then
      rm -f "$txt"; reject "pluginval exited with code $code"; return 1
    fi
    if ! grep -q '^SUCCESS$' "$txt"; then
      rm -f "$txt"; reject "pluginval exited 0 but printed no SUCCESS line"; return 1
    fi
    rm -f "$txt"; echo "PLUGINVAL VERDICT: PASS - pluginval exited 0 with SUCCESS$attempt_note"; return 0
  fi

  # A signal. Only SIGSEGV after the last test is acceptable.
  case $sig in
    *SIGSEGV*) ;;
    *) rm -f "$txt"; reject "unexpected signal: $sig"; return 1 ;;
  esac

  starts=$(sed -n 's/^Starting tests in: \(.*\)\.\.\.$/\1/p' "$txt" | sort)
  dones=$(sed -n 's/^Completed tests in \(.*\)$/\1/p' "$txt" | sort)
  last=$(sed -n 's/^Completed tests in \(.*\)$/\1/p' "$txt" | tail -n 1)
  f0=$(grep '^#0 ' "$txt" | head -n 1)
  f1=$(grep '^#1 ' "$txt" | head -n 1)
  midmsg=""
  if [ -z "$starts" ] || [ "$starts" != "$dones" ]; then
    midmsg="SIGSEGV while a test was running (started and completed tests differ)"
  else
    case $last in
      *"$FINAL_TEST") ;;
      *) midmsg="SIGSEGV before the final test '$FINAL_TEST' completed (last completed: $last)" ;;
    esac
  fi
  if [ -n "$midmsg" ]; then
    # Retry only on the known frames, none of ours, with at least one test started (and the failure marker
    # and the signal were checked above). Everything else fails with the message it always had.
    known=0
    case $f0 in *IEventHandler*operator\[\]*)
      case $f1 in *RunLoop::Impl::registerEventHandler*) known=1 ;; esac ;;
    esac
    if grep -E '^#[0-9]+ ' "$txt" | grep -qi 'Exitium'; then known=0; fi
    [ -n "$starts" ] || known=0
    rm -f "$txt"
    if [ "$first" = first ] && [ "$known" = 1 ]; then
      echo "PLUGINVAL VERDICT: KNOWN HOST CRASH MID-RUN - pluginval 1.0.4 event-loop use-after-free (JUCE fix 04e167d646) after '${last:-no test}'; retrying the whole validation call once"
      warn_gha "known pluginval 1.0.4 crash in the middle of a run, after '${last:-no test}'; the validation call is retried once"
      return 3
    fi
    reject "$midmsg"; return 1
  fi

  case $f0 in
    *IEventHandler*operator\[\]*) ;;
    *) rm -f "$txt"; reject "SIGSEGV with another frame #0: ${f0:-none}"; return 1 ;;
  esac
  case $f1 in
    *RunLoop::Impl::registerEventHandler*) ;;
    *) rm -f "$txt"; reject "SIGSEGV with another frame #1: ${f1:-none}"; return 1 ;;
  esac
  if grep -E '^#[0-9]+ ' "$txt" | grep -qi 'Exitium'; then
    rm -f "$txt"; reject "a frame of the backtrace mentions Exitium (the plugin is involved)"; return 1
  fi

  rm -f "$txt"
  echo "PLUGINVAL VERDICT: ACCEPTED KNOWN CRASH - pluginval 1.0.4 teardown use-after-free (JUCE fix 04e167d646), all tests had completed$attempt_note"
  warn_gha "known pluginval 1.0.4 teardown crash (JUCE fix 04e167d646), accepted"
  return 0
}

if [ "${1:-}" = "--classify" ] || [ "${1:-}" = "--classify-first" ]; then
  [ $# -eq 2 ] || { echo "usage: pluginval-run.sh --classify|--classify-first <captured-output-file>"; exit 2; }
  if [ "$1" = "--classify-first" ]; then classify "$2" first; else classify "$2"; fi
  exit $?
fi

# Self-test mode: attempt n "runs" by printing the n-th file. Only the first argument switches it on.
selftest=0
if [ "${1:-}" = "--selftest-attempts" ]; then
  [ $# -eq 3 ] || { echo "usage: pluginval-run.sh --selftest-attempts <file1> <file2>"; exit 2; }
  selftest=1; at1=$2; at2=$3
  set -- selftest-stand-in x
fi

[ $# -ge 2 ] || { echo "usage: pluginval-run.sh <pluginval> <pluginval arguments...> <bundle>"; exit 2; }
if [ "$selftest" = 0 ]; then
  command -v gdb >/dev/null 2>&1 || { echo "PLUGINVAL VERDICT: FAIL - gdb is not installed (it is required, see the header of $0)"; exit 1; }
fi

out=$(mktemp "${TMPDIR:-/tmp}/pv-out.XXXXXX") || exit 1
trap 'rm -f "$out"' EXIT

# run_attempt <n>: runs pluginval once under gdb and leaves its output in $out (and on the screen).
run_attempt() {
  n=$1; shift
  if [ "$selftest" = 1 ]; then
    if [ "$n" = 1 ]; then tee "$out" <"$at1"; else tee "$out" <"$at2"; fi
    return 0
  fi
  # shellcheck disable=SC2016  # $_exitcode is a gdb convenience variable, not a shell one
  # SIGPIPE is passed silently; randomization stays on (containers refuse to switch it off).
  gdb -q -batch \
    -ex 'set pagination off' \
    -ex 'set disable-randomization off' \
    -ex 'handle SIGPIPE nostop noprint pass' \
    -ex 'run' \
    -ex 'printf "PV_EXITCODE=%d\n", $_exitcode' \
    -ex 'bt 12' \
    --args "$@" 2>&1 | tee "$out"
}

run_attempt 1 "$@"
classify "$out" first
rc=$?
[ "$rc" = 3 ] || exit "$rc"

echo "PLUGINVAL: attempt 1 of 2 ended in the known mid-run crash (its full output is above); starting attempt 2 of 2"
attempt_note=" (reached on the second attempt)"
run_attempt 2 "$@"
classify "$out"
