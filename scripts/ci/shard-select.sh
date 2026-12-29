#!/usr/bin/env bash
# The selection logic of sanitizer-tests.sh in shard mode (docs/architecture.md 7.1.4, T-31). No test runs here:
# it reads two test listings and prints the tests of one shard, so scripts/preflight/test-sanitizer-shards.sh
# can check it on made-up lists.
#
#   shard-select.sh <k> <n> <selection> <full>
#
# <selection> and <full> are files with the output of the listing option -N: lines "  Test #12: name" and a
# closing "Total Tests: <count>". <selection> is the listing with the tier's filters, <full> the listing with
# no filter. Shard k of n takes the tests at positions k, k+n, k+2n, ... of <selection>. For each of them,
# in that order, it prints "<number in full><TAB><name>". The numbers of <selection> are not used: with a
# name filter they are not the numbers of the full list, so the tests are matched by their exact name.
# Exit 1 (nothing to trust) when a listing is incomplete, holds a name twice, or <full> lacks a test.
# An empty shard is not an error here; the caller decides. Exit 2: bad arguments.
set -euo pipefail
usage() { echo "usage: shard-select.sh <k> <n> <selection listing> <full listing>   (integers, 1 <= k <= n)" >&2; exit 2; }
[[ $# -eq 4 ]] || usage
[[ $1 =~ ^[1-9][0-9]{0,3}$ && $2 =~ ^[1-9][0-9]{0,3}$ ]] || usage
[[ $1 -le $2 ]] || usage
[[ -f $3 && -f $4 ]] || usage
LC_ALL=C awk -v k="$1" -v n="$2" '
  function die(msg) { print "shard-select: " msg > "/dev/stderr"; failed = 1; exit 1 }
  { sub(/\r$/, "") }
  /^ *Test +#[0-9]+: / {
    name = $0; sub(/^ *Test +#[0-9]+: /, "", name)
    num = $0; sub(/^ *Test +#/, "", num); sub(/:.*/, "", num)
    if (FILENAME == ARGV[1]) {
      if (name in selected) die("the selection lists a test twice: " name)
      selected[name] = 1; order[++count] = name
    } else {
      if (name in number) die("the full list holds a test twice: " name)
      number[name] = num; full_count++
    }
    next
  }
  /^Total Tests: [0-9]+$/ {
    if (FILENAME == ARGV[1]) { sel_total = $3; sel_seen = 1 } else { full_total = $3; full_seen = 1 }
  }
  END {
    if (failed) exit 1
    if (!sel_seen || sel_total + 0 != count + 0) die("the selection listing is incomplete")
    if (!full_seen || full_total + 0 != full_count + 0) die("the full listing is incomplete")
    for (i = k; i <= count; i += n) {
      if (!(order[i] in number)) die("not in the full list: " order[i])
      printf "%s\t%s\n", number[order[i]], order[i]
    }
  }
' "$3" "$4"
