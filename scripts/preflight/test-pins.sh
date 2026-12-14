#!/usr/bin/env bash
# Self-test of check-pins.rb (T-20): runs the checker on small made-up workflow files in a
# temporary directory and asserts pass or fail for each rule, so each rule is shown to fail when
# broken. Exit 0 = every case behaved as expected.
set -uo pipefail
here=$(cd -P "$(dirname "$0")" && pwd)
t=$(mktemp -d "${TMPDIR:-/tmp}/vs-pins-test.XXXXXX")
trap 'rm -rf "$t"' EXIT
fails=0
sha=0123456789abcdef0123456789abcdef01234567
dig=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef
# A plan file in the style of scripts/ci/plan.sh: JSON rows with an "os" value.
printf '%s\n' "ROW='{\"name\":\"a\",\"os\":\"ubuntu-22.04\"}'" "ROW2='{\"name\":\"b\",\"os\":\"macos-26\"}'" > "$t/plan-good.sh"
printf '%s\n' "ROW='{\"name\":\"a\",\"os\":\"ubuntu-latest\"}'" > "$t/plan-bad.sh"
printf '%s\n' "ROW='{\"name\":\"a\"}'" > "$t/plan-none.sh"

# expect LABEL pass|fail [PLANFILE]  (workflow YAML on stdin)
expect() {
  local label=$1 want=$2 plan=${3:-} d out rc args=()
  d=$(mktemp -d "$t/case.XXXXXX")
  cat > "$d/wf.yml"
  [[ -n $plan ]] && args=(--plan "$t/$plan")
  out=$(ruby "$here/check-pins.rb" "${args[@]}" "$d" 2>&1); rc=$?
  if [[ $want == pass && $rc -eq 0 ]] || [[ $want == fail && $rc -eq 1 ]]; then
    echo "pins self-test: ok: $label ($want)"
  else
    echo "pins self-test: FAIL: $label expected $want, got rc=$rc: $out" >&2
    fails=$((fails + 1))
  fi
}
# job SNIPPET: a workflow whose one job has the given runs-on and one step with the given uses
wf() { printf 'on: workflow_dispatch\njobs:\n  j:\n    runs-on: %s\n    steps:\n      - uses: %s\n' "$1" "$2"; }

expect "valid SHA, versioned runner" pass < <(wf ubuntu-24.04 "actions/checkout@$sha # v7")
expect "action with a path, valid SHA" pass < <(wf ubuntu-24.04 "github/codeql-action/upload-sarif@$sha")
expect "tag ref" fail < <(wf ubuntu-24.04 "actions/checkout@v4")
expect "branch ref" fail < <(wf ubuntu-24.04 "actions/checkout@main")
expect "no ref" fail < <(wf ubuntu-24.04 "actions/checkout")
expect "short SHA" fail < <(wf ubuntu-24.04 "actions/checkout@${sha:0:7}")
expect "39-digit SHA" fail < <(wf ubuntu-24.04 "actions/checkout@${sha:0:39}")
expect "41-digit SHA" fail < <(wf ubuntu-24.04 "actions/checkout@${sha}a")
expect "upper-case SHA" fail < <(wf ubuntu-24.04 "actions/checkout@${sha^^}")
expect "local action" pass < <(wf ubuntu-24.04 "./.github/actions/thing")
expect "docker ref with digest" pass < <(wf ubuntu-24.04 "docker://alpine@sha256:$dig")
expect "docker ref without digest" fail < <(wf ubuntu-24.04 "docker://alpine:3.20")
expect "docker ref with a short digest" fail < <(wf ubuntu-24.04 "docker://alpine@sha256:abc")
expect "expression in uses" fail < <(wf ubuntu-24.04 '"actions/checkout@${{ env.REF }}"')
expect "reusable workflow at job level, tag" fail <<Y
on: workflow_dispatch
jobs:
  j:
    uses: owner/repo/.github/workflows/x.yml@v1
Y
expect "reusable workflow at job level, SHA" pass <<Y
on: workflow_dispatch
jobs:
  j:
    uses: owner/repo/.github/workflows/x.yml@$sha
Y
expect "composite-action step with a tag" fail <<Y
name: c
runs:
  using: composite
  steps:
    - uses: actions/cache@v4
Y

expect "ubuntu-latest scalar" fail < <(wf ubuntu-latest "actions/checkout@$sha")
expect "windows-latest scalar" fail < <(wf windows-latest "actions/checkout@$sha")
expect "macos-latest scalar" fail < <(wf macos-latest "actions/checkout@$sha")
expect "bare ubuntu" fail < <(wf ubuntu "actions/checkout@$sha")
expect "self-hosted alone" fail < <(wf self-hosted "actions/checkout@$sha")
expect "versioned labels (ubuntu-22.04-arm, windows-11-arm, macos-26, windows-2025)" pass <<Y
on: workflow_dispatch
jobs:
  a: {runs-on: ubuntu-22.04-arm, steps: [{run: x}]}
  b: {runs-on: windows-11-arm, steps: [{run: x}]}
  c: {runs-on: macos-26, steps: [{run: x}]}
  d: {runs-on: windows-2025, steps: [{run: x}]}
Y
expect "ubuntu-latest in a list" fail <<Y
on: workflow_dispatch
jobs:
  j:
    runs-on: [self-hosted, ubuntu-latest]
    steps: [{run: x}]
Y
expect "versioned label in a list" pass <<Y
on: workflow_dispatch
jobs:
  j:
    runs-on: [ubuntu-24.04]
    steps: [{run: x}]
Y
expect "labels mapping with -latest" fail <<Y
on: workflow_dispatch
jobs:
  j:
    runs-on: {labels: ubuntu-latest}
    steps: [{run: x}]
Y
expect "runner group without labels" fail <<Y
on: workflow_dispatch
jobs:
  j:
    runs-on: {group: big}
    steps: [{run: x}]
Y
expect "ubuntu-latest in a matrix list" fail <<Y
on: workflow_dispatch
jobs:
  j:
    runs-on: \${{ matrix.os }}
    strategy:
      matrix:
        os: [ubuntu-24.04, ubuntu-latest]
    steps: [{run: x}]
Y
expect "versioned matrix list" pass <<Y
on: workflow_dispatch
jobs:
  j:
    runs-on: \${{ matrix.os }}
    strategy:
      matrix:
        os: [ubuntu-24.04, macos-26]
    steps: [{run: x}]
Y
expect "ubuntu-latest in a matrix include" fail <<Y
on: workflow_dispatch
jobs:
  j:
    runs-on: \${{ matrix.os }}
    strategy:
      matrix:
        include:
          - {os: ubuntu-24.04, n: a}
          - {os: ubuntu-latest, n: b}
    steps: [{run: x}]
Y
expect "versioned matrix include" pass <<Y
on: workflow_dispatch
jobs:
  j:
    runs-on: \${{ matrix.os }}
    strategy:
      matrix:
        include:
          - {os: windows-2025, n: a}
          - {os: ubuntu-22.04-arm, n: b}
    steps: [{run: x}]
Y
expect "matrix key with no values" fail <<Y
on: workflow_dispatch
jobs:
  j:
    runs-on: \${{ matrix.os }}
    strategy:
      matrix:
        name: [a]
    steps: [{run: x}]
Y
expect "unresolvable expression" fail <<Y
on: workflow_dispatch
jobs:
  j:
    runs-on: \${{ inputs.runner }}
    steps: [{run: x}]
Y
expect "expression with a conditional" fail <<Y
on: workflow_dispatch
jobs:
  j:
    runs-on: \${{ github.event_name == 'push' && 'ubuntu-24.04' || 'ubuntu-latest' }}
    steps: [{run: x}]
Y
MXPLAN='    runs-on: ${{ matrix.os }}
    strategy:
      matrix:
        include: ${{ fromJSON(needs.plan.outputs.matrix) }}
    steps: [{run: x}]'
expect "matrix from an expression, no plan file" fail <<Y
on: workflow_dispatch
jobs:
  j:
$MXPLAN
Y
expect "matrix from an expression, plan file with versioned labels" pass plan-good.sh <<Y
on: workflow_dispatch
jobs:
  j:
$MXPLAN
Y
expect "matrix from an expression, plan file with ubuntu-latest" fail plan-bad.sh <<Y
on: workflow_dispatch
jobs:
  j:
$MXPLAN
Y
expect "matrix from an expression, plan file without os values" fail plan-none.sh <<Y
on: workflow_dispatch
jobs:
  j:
$MXPLAN
Y

expect "container image without digest" fail <<Y
on: workflow_dispatch
jobs:
  j:
    runs-on: ubuntu-24.04
    container: ubuntu:22.04
    steps: [{run: x}]
Y
expect "container mapping image with a tag only" fail <<Y
on: workflow_dispatch
jobs:
  j:
    runs-on: ubuntu-24.04
    container:
      image: ubuntu:22.04
    steps: [{run: x}]
Y
expect "container image with digest" pass <<Y
on: workflow_dispatch
jobs:
  j:
    runs-on: ubuntu-24.04
    container:
      image: ubuntu:22.04@sha256:$dig
    steps: [{run: x}]
Y
expect "service image without digest" fail <<Y
on: workflow_dispatch
jobs:
  j:
    runs-on: ubuntu-24.04
    services:
      db:
        image: postgres:16
    steps: [{run: x}]
Y
expect "service image with digest" pass <<Y
on: workflow_dispatch
jobs:
  j:
    runs-on: ubuntu-24.04
    services:
      db:
        image: postgres@sha256:$dig
    steps: [{run: x}]
Y
expect "unparsable YAML" fail <<Y
jobs: [x
  : : {
Y

if [[ $fails -gt 0 ]]; then
  echo "pins self-test: $fails case(s) FAILED" >&2
  exit 1
fi
echo "pins self-test: all cases passed"
