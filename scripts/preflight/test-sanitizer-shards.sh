#!/usr/bin/env bash
# Self-test of the sanitizer job's sharding (T-31; scripts/ci/shard-select.sh and sanitizer-tests.sh).
#   Part 1: the selection logic on made-up listings: for several list lengths and shard counts the shards are
#           disjoint and together the whole list, in order; names with spaces, quotes and regex characters
#           survive; bad arguments and bad listings fail.
#   Part 2: the real sanitizer-tests.sh on a made-up test tree with the real ctest (stand-ins only for
#           check-tiers.sh, test-jobs.sh and xvfb-run): the tests that run are exactly the shard's, a shard
#           with no test fails, and without arguments everything of the selection runs.
# Exit 0 = every case behaved as expected.
set -uo pipefail
here=$(cd -P "$(dirname "$0")" && pwd)
ci=$here/../ci
t=$(mktemp -d "${TMPDIR:-/tmp}/vs-shard-test.XXXXXX") || exit 1
trap 'rm -rf "${t:?}"' EXIT
fails=0
pass() { echo "shards self-test: ok: $1"; }
bad() { echo "shards self-test: FAIL: $1" >&2; fails=$((fails + 1)); }
# check LABEL COMMAND...
check() { local label=$1; shift; if "$@"; then pass "$label"; else bad "$label"; fi; }

# Name number i: all of them carry characters that a shell, a regex or awk could mangle.
name() {
  case $(($1 % 6)) in
    0) printf 'plain %d' "$1" ;;
    1) printf 'a "quoted" name %d' "$1" ;;
    2) printf "it's [tag] (x|y) %d .*+?^\$" "$1" ;;
    3) printf 'back\\slash \\n \\t %d' "$1" ;;
    4) printf 'ns::Thing: #%d: Test #999: x %%s $HOME `id`' "$1" ;;
    5) printf '  two leading blanks %d, and,commas; &' "$1" ;;
  esac
}

# Part 1 ----------------------------------------------------------------------------------------
# The full list has more tests than are selected (every third one is not). The selection listing numbers
# its tests 1..m, as ctest does after a name filter, so a selector that used those numbers would fail here.
i=0
while [[ $i -lt 2600 ]]; do i=$((i + 1)); name "$i"; printf '\n'; done > "$t/names"
for len in 0 1 2 3 7 8 1699 1700; do
  awk -v len="$len" -v sel="$t/sel" -v full="$t/full" -v want="$t/want" '
    BEGIN { printf "" > sel; printf "" > full; printf "" > want }
    s < len || NR <= 3 {
      f++; printf "  Test #%d: %s\n", f, $0 > full
      if (NR % 3 != 1 && s < len) { s++; printf "  Test  #%d: %s\n", s, $0 > sel; printf "%d\t%s\n", f, $0 > want }
    }
    END { printf "\nTotal Tests: %d\n", f > full; printf "\nTotal Tests: %d\n", s > sel }
  ' "$t/names"
  check "made-up selection of length $len has that length" test "$(($(wc -l < "$t/want")))" -eq "$len"
  for n in 1 2 3; do
    : > "$t/union"; rc=0; sizes=""
    k=0
    while [[ $k -lt $n ]]; do
      k=$((k + 1))
      bash "$ci/shard-select.sh" "$k" "$n" "$t/sel" "$t/full" > "$t/shard" 2>"$t/err" || rc=1
      cat "$t/shard" >> "$t/union"
      sizes="$sizes $(($(wc -l < "$t/shard")))"
      awk -v k="$k" -v n="$n" '(NR - 1) % n == k - 1' "$t/want" | cmp -s - "$t/shard" || rc=1
    done
    check "length $len, $n shard(s): shard k holds positions k, k+n, ... (sizes$sizes)" test "$rc" -eq 0
    check "length $len, $n shard(s): no test in two shards" test -z "$(LC_ALL=C sort "$t/union" | uniq -d)"
    cmp -s <(LC_ALL=C sort "$t/union") <(LC_ALL=C sort "$t/want"); rc=$?
    check "length $len, $n shard(s): the union is the whole list, names unchanged" test "$rc" -eq 0
  done
done

# refuses LABEL WANTED_RC ARGS...
refuses() {
  local label=$1 want=$2 rc; shift 2
  bash "$ci/shard-select.sh" "$@" >/dev/null 2>&1; rc=$?
  check "$label (rc=$rc, expected $want)" test "$rc" -eq "$want"
}
for a in "0 2" "3 2" "a 2" "1 b" "-1 2" "1 0" "01 2" "1.5 2" "1+0 2"; do
  refuses "shard-select refuses k n = $a" 2 "${a% *}" "${a#* }" "$t/sel" "$t/full"
done
refuses "shard-select refuses three arguments" 2 1 2 "$t/sel"
printf '  Test #1: a\n' > "$t/cut"
printf '  Test #1: a\n  Test #2: b\n\nTotal Tests: 3\n' > "$t/short"
printf '  Test #1: a\n  Test #2: a\n\nTotal Tests: 2\n' > "$t/twice"
printf '  Test #1: a\n\nTotal Tests: 1\n' > "$t/one"
printf '  Test #1: b\n\nTotal Tests: 1\n' > "$t/other"
refuses "a selection listing without its total fails" 1 1 2 "$t/cut" "$t/one"
refuses "a selection listing with fewer lines than its total fails" 1 1 2 "$t/short" "$t/one"
refuses "a full listing without its total fails" 1 1 2 "$t/one" "$t/cut"
refuses "a selection with one name twice fails" 1 1 2 "$t/twice" "$t/one"
refuses "a full list with one name twice fails" 1 1 2 "$t/one" "$t/twice"
refuses "a selected test missing from the full list fails" 1 1 1 "$t/one" "$t/other"

# Part 2 ----------------------------------------------------------------------------------------
w=$t/work
mkdir -p "$w/scripts/ci" "$w/bin"
cp "$ci/sanitizer-tests.sh" "$ci/shard-select.sh" "$w/scripts/ci/"
echo 'exit 0' > "$w/scripts/check-tiers.sh"
echo 'echo 2' > "$w/scripts/test-jobs.sh"
printf '#!/bin/sh\n[ "$1" = -a ] && shift\nexec "$@"\n' > "$w/bin/xvfb-run"
chmod +x "$w/bin/xvfb-run"
true_bin=$(type -P true)
# tree DIR COUNT: COUNT tests with awkward names (every fourth one slow), the two host tests in between.
tree() {
  local i=0 n
  mkdir -p "$1/build"
  {
    while [[ $i -lt $2 ]]; do
      i=$((i + 1)); n=$(name "$i")
      printf 'add_test([==[%s]==] "%s")\n' "$n" "$true_bin"
      [[ $((i % 4)) -eq 0 ]] && printf 'set_tests_properties([==[%s]==] PROPERTIES LABELS "slow")\n' "$n"
      [[ $i -eq 2 ]] && printf 'add_test(host_smoke "%s")\nadd_test(host_smoke_bside "%s")\n' "$true_bin" "$true_bin"
    done
  } > "$1/build/CTestTestfile.cmake"
}
# run TIER ARGS... in $dir; leaves the output in $t/out and the names of the tests run in $t/ran.
run() {
  local tier=$1 rc; shift
  (cd "$dir" && PATH="$w/bin:$PATH" TESTS=$tier bash "$w/scripts/ci/sanitizer-tests.sh" "$@") > "$t/out" 2>&1; rc=$?
  sed -n 's/^ *[0-9]*\/[0-9]* Test *#[0-9]*: \(.*\) \.\.\.* *Passed .*$/\1/p' "$t/out" | LC_ALL=C sort > "$t/ran"
  return $rc
}
# expected TIER COUNT K N: the names shard K of N must run.
expected() {
  local i=0 p=0
  while [[ $i -lt $2 ]]; do
    i=$((i + 1))
    [[ $1 == smoke && $((i % 4)) -eq 0 ]] && continue
    if [[ $((p % $4)) -eq $(($3 - 1)) ]]; then name "$i"; printf '\n'; fi
    p=$((p + 1))
  done | LC_ALL=C sort
}
# ran_exactly RC: the last run succeeded and ran exactly the tests of $t/exp.
ran_exactly() { [[ $1 -eq 0 ]] && cmp -s "$t/exp" "$t/ran"; }
dir=$t/tree13; tree "$dir" 13
for tier in full smoke; do
  run "$tier"; rc=$?
  expected "$tier" 13 1 1 > "$t/exp"
  all=$(($(wc -l < "$t/exp")))
  check "sanitizer-tests.sh without arguments runs the whole $tier selection ($all tests)" ran_exactly "$rc"
  for n in 2 3; do
    k=0
    while [[ $k -lt $n ]]; do
      k=$((k + 1))
      run "$tier" "$k" "$n"; rc=$?
      expected "$tier" 13 "$k" "$n" > "$t/exp"
      mine=$(($(wc -l < "$t/exp")))
      check "sanitizer-tests.sh $k $n ($tier) runs exactly its $mine tests" ran_exactly "$rc"
      check "sanitizer-tests.sh $k $n ($tier) prints both counts" \
        grep -q "^shard $k of $n: runs $mine of the $all tests of the selection\$" "$t/out"
    done
  done
done
dir=$t/tree1; tree "$dir" 1
run full 1 2; rc=$?
name 1 > "$t/exp"; echo >> "$t/exp"
check "one test, shard 1 of 2 runs it" ran_exactly "$rc"
run full 2 2; rc=$?
check "a shard with no test: exit status 1 (got $rc)" test "$rc" -eq 1
check "a shard with no test: nothing runs" test ! -s "$t/ran"
check "a shard with no test: says so" grep -q "has no test to run" "$t/out"
# A failing test must fail its shard (and the run without arguments), with its output shown; the other shard passes.
dir=$t/failing; mkdir -p "$dir/build"
printf '#!/bin/sh\necho "output of the failing test"\nexit 3\n' > "$w/bin/failing-test"; chmod +x "$w/bin/failing-test"
printf 'add_test(one "%s")\nadd_test(two "%s")\nadd_test(three "%s")\n' "$true_bin" "$w/bin/failing-test" "$true_bin" > "$dir/build/CTestTestfile.cmake"
run full 1 2; rc=$?
check "a failing test in shard 2: shard 1 passes (got $rc)" test "$rc" -eq 0
run full 2 2; rc=$?
check "a failing test in shard 2: shard 2 fails (got $rc)" test "$rc" -ne 0
check "a failing test in shard 2: its output is shown" grep -q "output of the failing test" "$t/out"
run full; rc=$?
check "a failing test: the run without arguments fails (got $rc)" test "$rc" -ne 0
# ctest adds the setup test of a fixture by itself, so -I would run more than the shard's tests: refused, nothing runs.
dir=$t/fixture; mkdir -p "$dir/build"
{
  printf 'add_test(one "%s")\nadd_test(setup "%s")\nadd_test(three "%s")\n' "$true_bin" "$true_bin" "$true_bin"
  printf 'set_tests_properties(setup PROPERTIES FIXTURES_SETUP f)\nset_tests_properties(three PROPERTIES FIXTURES_REQUIRED f)\n'
} > "$dir/build/CTestTestfile.cmake"
run full 1 2; rc=$?
check "ctest would run a test of another shard: exit status 1 (got $rc)" test "$rc" -eq 1
check "ctest would run a test of another shard: nothing runs" test ! -s "$t/ran"
check "ctest would run a test of another shard: says so" grep -q "would not run exactly the shard's tests" "$t/out"
for a in "0 2" "3 2" "x 2" "1 x" "1" "1 2 3"; do
  # shellcheck disable=SC2086
  run full $a; rc=$?
  check "sanitizer-tests.sh refuses the arguments '$a': exit status 2 (got $rc)" test "$rc" -eq 2
  check "sanitizer-tests.sh refuses the arguments '$a': usage message" grep -q "^usage: sanitizer-tests.sh" "$t/out"
done

if [[ $fails -gt 0 ]]; then
  echo "shards self-test: $fails case(s) FAILED" >&2
  exit 1
fi
echo "shards self-test: all cases passed"
