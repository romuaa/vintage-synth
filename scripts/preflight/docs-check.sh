#!/usr/bin/env bash
# Repository hygiene checks that need no build (the `docs` step of scripts/preflight.sh; also
# runnable alone). Reads the repository, writes nothing into it. Exit 0 = all pass.
#
#   1. No third-party brand names (project rule in CLAUDE.md), using the deny-list file
#      scripts/preflight/names.sha256, a list of hashes: the names are not stored in the repository.
#   2. No "Claude-Session:" trailer in the commit messages of the current branch (relative to main).
#   3. Every workflow YAML parses; trigger policy over every workflow (workflow_dispatch only, plus
#      the security.yml allow-list; self-tested by test-workflow-triggers.sh); the JSON row strings of the CI plan
#      (scripts/ci/plan.sh) are valid JSON; and the plan script, run for every `targets` value and every `tests` value, selects exactly the documented
#      rows, jobs and test tier (the table below), refuses release=true with tests=smoke, and writes the
#      tier into the run summary, so the `if:` conditions and the docs cannot drift apart; and the use of the
#      tier is read as text (build.yml and scripts/ci/run-tests.sh, sanitizer-tests.sh): one always-run smoke step
#      (-LE slow) and one slow step (-L slow) with if: tests == full per build row, the sanitizer job takes the
#      tier from the plan and runs as two shards whose matrix, name and <k> <n> call agree, 60 minutes each.
#      The self-tests of the shard selection (test-sanitizer-shards.sh) and of the bundle merge
#      (test-merge-bundles.sh) pass.
#      resources/release/IDENTITY.txt and IDENTITY-BSIDE.txt agree with CMakeLists.txt (bundle identifier, class
#      IDs from the manufacturer and plugin code) and share nothing; no workflow turns B-Side off in a release run.
#      Supply-chain pins over every workflow (and composite action): each `uses:` is local, a full
#      40-digit lowercase commit SHA, or a docker image with @sha256: digest; each runner label is versioned
#      (no -latest, no bare family; ${{ matrix.* }} resolved, the matrix rows of scripts/ci/plan.sh included;
#      unresolvable fails); container and service images carry a digest (T-20; scripts/preflight/check-pins.rb,
#      self-tested by test-pins.sh).
#   4. Source layout: source/common includes nothing from an instrument directory; the JUCE-free
#      directories include no JUCE header; no two files differ only by case; no Python bytecode
#      (`__pycache__/`, `*.pyc`, `*.pyo`) is tracked; no tracked file, text or binary, contains an
#      absolute home path (macOS, Windows or Linux user directory followed by a user name).
#      No std::getenv or std::fopen outside tests/support/Env.h (a Windows-only build error).
#      No statement straight after Catch2's FAIL (...) in tests/**/*.cpp and *.h (MSVC C4702, an error in the
#      Windows builds; T-30; scripts/preflight/check-after-fail.py, self-tested by test-after-fail.sh).
#   5. Shell scripts pass `bash -n` (and shellcheck at error severity, when it is installed).
#   6. The self-test of the pluginval teardown-crash wrapper (scripts/linux-check/pluginval-run-selftest.sh).
set -uo pipefail

here=$(cd -P "$(dirname "$0")" && pwd)
repo=$(cd -P "$here/../.." && pwd)
cd "$repo" || exit 2
fails=0
fail() { echo "docs-check: FAIL: $*" >&2; fails=$((fails + 1)); }
ok() { echo "docs-check: ok: $*"; }

tmp=$(mktemp -d "${TMPDIR:-/tmp}/vs-docs-check.XXXXXX")
trap 'rm -rf "$tmp"' EXIT

# Files under version control (tracked + new, not ignored), minus submodules and deleted files.
git ls-files -z --cached --others --exclude-standard \
  | while IFS= read -r -d '' f; do
      case $f in external/*) continue ;; esac
      [[ -f $f ]] && printf '%s\0' "$f"
    done > "$tmp/files"

# 1. Brand names -------------------------------------------------------------------------------
if python3 scripts/preflight/name-check.py --check < "$tmp/files"; then
  ok "no third-party brand or model names (hashed list: scripts/preflight/names.sha256)"
else
  fail "third-party brand or model names found (project rule; see the lines above)"
fi

# 2. Commit trailers ---------------------------------------------------------------------------
base=""
for c in main origin/main; do git rev-parse --verify -q "$c" >/dev/null && { base=$c; break; }; done
if [[ -z $base ]]; then
  echo "docs-check: skip: no 'main' branch to compare the commit messages against"
else
  bad_c=$(git log "$base"..HEAD --format='%h' --grep='^Claude-Session:' || true)
  if [[ -n $bad_c ]]; then
    fail "commits with a Claude-Session: line since $base: $(echo "$bad_c" | tr '\n' ' ')"
  else
    ok "no Claude-Session: trailers in $(git rev-list --count "$base"..HEAD) commit(s) since $base"
  fi
fi

# 3. Workflows ---------------------------------------------------------------------------------
if ! command -v ruby >/dev/null 2>&1; then
  echo "docs-check: skip: ruby not found (needed to parse the workflow YAML)"
  fail "ruby not found: the supply-chain pins check (T-20) did not run"
else
  for wf in .github/workflows/*.yml .github/workflows/*.yaml; do
    [[ -f $wf ]] || continue
    if ruby -ryaml -e 'YAML.load_file(ARGV[0])' "$wf" 2>"$tmp/err"; then
      ok "$wf parses as YAML"
    else
      fail "$wf does not parse: $(head -n 1 "$tmp/err")"
    fi
  done
  # Trigger policy over every workflow: workflow_dispatch only, except the allow-list for
  # security.yml (see test-workflow-triggers.sh). The self-test proves the check can fail.
  while IFS= read -r line; do
    case $line in
      ok\ *) ok "trigger policy: ${line#ok }" ;;
      fail\ *) fail "trigger policy: ${line#fail }" ;;
    esac
  done < <(scripts/preflight/test-workflow-triggers.sh check .github/workflows 2>&1)
  if scripts/preflight/test-workflow-triggers.sh >"$tmp/selftest" 2>&1; then
    ok "trigger policy self-test passes"
  else
    fail "trigger policy self-test: $(grep FAIL "$tmp/selftest" | head -n 2 | tr '\n' ' ')"
  fi
  # Supply-chain pins (T-20): uses: by commit SHA, versioned runner images, container images by digest.
  # Fail closed: a checker that died (exit status non-zero, no "fail" line) or printed nothing is a failure.
  pins_out=$(ruby scripts/preflight/check-pins.rb --plan scripts/ci/plan.sh .github/workflows .github/actions 2>&1); pins_rc=$?
  pins_ok=0; pins_fail=0
  while IFS= read -r line; do
    case $line in
      ok\ *) pins_ok=$((pins_ok + 1)); ok "pins: ${line#ok }" ;;
      fail\ *) pins_fail=$((pins_fail + 1)); fail "pins: ${line#fail }" ;;
    esac
  done <<< "$pins_out"
  if [[ $pins_rc -ne 0 && $pins_fail -eq 0 ]]; then
    fail "pins: check-pins.rb exited $pins_rc without a result line: $(printf '%s' "$pins_out" | head -n 2 | tr '\n' ' ')"
  elif [[ $pins_rc -eq 0 && $pins_ok -eq 0 ]]; then
    fail "pins: check-pins.rb printed no result line (the check did not run)"
  fi
  if scripts/preflight/test-pins.sh >"$tmp/selftest" 2>&1; then
    ok "pins self-test passes ($(grep -c ': ok:' "$tmp/selftest") cases)"
  else
    fail "pins self-test: $(grep FAIL "$tmp/selftest" | head -n 2 | tr '\n' ' ')"
  fi
  # JSON row strings: every '{...}' single-quoted shell literal that starts with {"name" in the plan script.
  n=0
  while IFS= read -r row; do
    n=$((n + 1))
    printf '%s' "$row" | ruby -rjson -e 'JSON.parse(STDIN.read)' 2>/dev/null || fail "invalid JSON row in scripts/ci/plan.sh: $row"
  done < <(grep -o "'{\"name\":[^']*}'" scripts/ci/plan.sh | sed "s/^'//; s/'\$//")
  [[ $n -ge 5 ]] && ok "$n JSON matrix rows in scripts/ci/plan.sh are valid JSON" || fail "expected at least 5 JSON rows in scripts/ci/plan.sh, found $n"

  # Run the plan script for every target and compare with the documented table. The workflow's step with the id
  # `plan` of the job `plan` must be the call of exactly that script.
  plan_run=$(ruby -ryaml -e '
    y = YAML.load_file(".github/workflows/build.yml")
    step = y["jobs"]["plan"]["steps"].find { |s| s["id"] == "plan" }
    puts step["run"].to_s.strip if step' 2>/dev/null)
  cp scripts/ci/plan.sh "$tmp/plan.sh" 2>/dev/null
  if [[ $plan_run != "bash scripts/ci/plan.sh" ]]; then
    fail "build.yml: the step 'plan' of the job 'plan' is '$plan_run', expected 'bash scripts/ci/plan.sh'"
  elif [[ ! -s $tmp/plan.sh ]]; then
    fail "scripts/ci/plan.sh is missing"
  elif ! command -v jq >/dev/null 2>&1; then
    echo "docs-check: skip: jq not found (needed to run the CI plan step)"
  else
    # target | rows | distros sanitizers windows_bundle linux_bundle   (the documented table; the test tier,
    # full or smoke, follows as the last flag, and every row is checked with both values of `tests`)
    while IFS='|' read -r target rows flags; do
     for tier in full smoke; do
      : > "$tmp/out"; : > "$tmp/summary"
      if ! TARGETS=$target TESTS=$tier RELEASE=false GITHUB_OUTPUT=$tmp/out GITHUB_STEP_SUMMARY=$tmp/summary GITHUB_SHA=x GITHUB_REF_NAME=y \
           bash "$tmp/plan.sh" >/dev/null 2>"$tmp/err"; then
        fail "plan step failed for targets=$target tests=$tier: $(head -n 1 "$tmp/err")"; continue
      fi
      got_rows=$(sed -n 's/^matrix=//p' "$tmp/out" | jq -r 'map(.name) | join(",")' 2>/dev/null)
      got_flags=$(grep -v '^matrix=' "$tmp/out" | sed 's/^[a-z_]*=//' | tr '\n' ' ' | sed 's/ $//')
      want_flags="$flags $tier"
      if [[ $got_rows == "$rows" && $got_flags == "$want_flags" ]] && grep -q "tests = \`$tier\`" "$tmp/summary" \
         && grep -q "test tier: \*\*$tier\*\*" "$tmp/summary"; then
        ok "plan targets=$target tests=$tier -> $rows | $want_flags"
      else
        fail "plan targets=$target tests=$tier: got '$got_rows' | '$got_flags' (summary: $(grep -c "$tier" "$tmp/summary") lines name the tier), documented '$rows' | '$want_flags'"
      fi
     done
    done <<'TABLE'
windows|windows-x64,windows-arm64|false false true false
linux-x64|linux-x64|true false false false
linux|linux-x64,linux-arm64|true true false true
no-macos|windows-x64,windows-arm64,linux-x64,linux-arm64|true true true true
all|macos-universal,windows-x64,windows-arm64,linux-x64,linux-arm64|true true true true
TABLE
    # The flag order above is: distros sanitizers windows_bundle linux_bundle tests (order of the echo lines).
    # The plan step refuses what it must: a release with the smoke tier, an unknown tier, an unknown target.
    for bad in "no-macos smoke true" "no-macos bogus false" "bogus full false"; do
      read -r b_targets b_tests b_release <<<"$bad"
      : > "$tmp/out"; : > "$tmp/summary"
      if TARGETS=$b_targets TESTS=$b_tests RELEASE=$b_release GITHUB_OUTPUT=$tmp/out GITHUB_STEP_SUMMARY=$tmp/summary GITHUB_SHA=x GITHUB_REF_NAME=y \
           bash "$tmp/plan.sh" >/dev/null 2>&1; then
        fail "plan step accepted targets=$b_targets tests=$b_tests release=$b_release (it must refuse)"
      else
        ok "plan step refuses targets=$b_targets tests=$b_tests release=$b_release"
      fi
    done
    if TARGETS=all TESTS=full RELEASE=true GITHUB_OUTPUT=$tmp/out GITHUB_STEP_SUMMARY=$tmp/summary GITHUB_SHA=x GITHUB_REF_NAME=y \
         bash "$tmp/plan.sh" >/dev/null 2>&1; then
      ok "plan step accepts a release run with tests=full"
    else
      fail "plan step refuses targets=all tests=full release=true (it must accept)"
    fi
  fi
fi

# Permissions of build.yml (contract 10.2): the workflow default is `contents: read` and nothing else; only
# the `package` job may write, and then exactly `contents: write` (no other scope, no write-all).
if command -v ruby >/dev/null 2>&1; then
  perm_report=$(ruby -ryaml -e '
    y = YAML.load_file(".github/workflows/build.yml")
    bad = []
    top = y["permissions"]
    bad << "workflow default is #{top.inspect}, expected {contents: read}" unless top == { "contents" => "read" }
    y["jobs"].each do |name, j|
      p = j["permissions"]
      next if p.nil?
      if name == "package"
        bad << "package has #{p.inspect}, expected exactly {contents: write}" unless p == { "contents" => "write" }
      else
        bad << "job #{name} sets permissions #{p.inspect}" if p.is_a?(String) || p.values.include?("write")
      end
    end
    bad << "package job has no permissions block" unless (y["jobs"]["package"] || {})["permissions"]
    puts bad' 2>&1)
  if [[ -z $perm_report ]]; then
    ok "build.yml permissions: default read; only the package job has contents: write and nothing more"
  else
    fail "build.yml permissions: $perm_report"
  fi
fi

# How the plan's `tests` output is USED (contract 7.1.5 item 2). In build.yml no step runs ctest inline: the build
# job has exactly one step `run-tests.sh smoke` (always runs) and exactly one `run-tests.sh slow` (only with
# tests=full); the sanitizer job takes the tier from the plan (TESTS) and has one step `sanitizer-tests.sh <k> <n>`
# whose n is the number of matrix shards. In the
# scripts: run-tests.sh gives `smoke` -LE slow and `slow` -L slow and passes that label to every ctest call;
# sanitizer-tests.sh adds -LE slow only when TESTS is smoke and never runs -L slow. Plain text matching.
if command -v ruby >/dev/null 2>&1; then
  tier_report=$(ruby -ryaml -e '
    y = YAML.load_file(".github/workflows/build.yml")
    bad = []
    calls = ->(job, script) { y["jobs"][job]["steps"].select { |s| s["run"].to_s.include?(script) } }
    inline = ->(job) { y["jobs"][job]["steps"].select { |s| s["run"].to_s.include?("ctest") } }
    bad << "build job: a step runs ctest inline (#{inline.("build").size}); the tiers run through scripts/ci/run-tests.sh" unless inline.("build").empty?
    b = calls.("build", "scripts/ci/run-tests.sh")
    smoke = b.select { |s| s["run"].strip == "bash scripts/ci/run-tests.sh smoke" }
    slow = b.select { |s| s["run"].strip == "bash scripts/ci/run-tests.sh slow" }
    bad << "build job: #{b.size} run-tests.sh steps, expected 2" unless b.size == 2
    bad << "build job: #{smoke.size} smoke-tier steps, expected 1" unless smoke.size == 1
    bad << "build job: the smoke-tier step has an if: (#{smoke[0]["if"].inspect}), it must always run" if smoke.size == 1 && smoke[0].key?("if")
    bad << "build job: #{slow.size} slow-test steps, expected 1" unless slow.size == 1
    if slow.size == 1 && slow[0]["if"].to_s.strip != "needs.plan.outputs.tests == '"'"'full'"'"'"
      bad << "build job: the slow-test step has if: #{slow[0]["if"].inspect}, expected needs.plan.outputs.tests == '"'"'full'"'"'"
    end
    sj = y["jobs"]["linux-sanitizers"]
    sc = calls.("linux-sanitizers", "scripts/ci/sanitizer-tests.sh")
    bad << "sanitizer job: a step runs ctest inline" unless inline.("linux-sanitizers").empty?
    bad << "sanitizer job: #{sc.size} sanitizer-tests.sh steps, expected 1" unless sc.size == 1
    bad << "sanitizer job: TESTS is not taken from needs.plan.outputs.tests" unless sj["env"].to_h["TESTS"].to_s.delete(" ") == "${{needs.plan.outputs.tests}}"
    # Two shards (T-31): the matrix rows, the job name and the <k> <n> of the call must agree.
    shards = sj["strategy"].to_h
    mx = shards["matrix"].to_h
    bad << "sanitizer job: the matrix is #{mx.inspect}, expected shard: [1, 2]" unless mx == { "shard" => [1, 2] }
    n = mx["shard"].is_a?(Array) ? mx["shard"].size : 0
    bad << "sanitizer job: fail-fast is not false" unless shards["fail-fast"] == false
    want = "bash scripts/ci/sanitizer-tests.sh ${{ matrix.shard }} #{n}"
    bad << "sanitizer job: the test step is #{sc[0]["run"].strip.inspect}, expected #{want.inspect} (one shard per matrix row)" if sc.size == 1 && sc[0]["run"].strip != want
    bad << "sanitizer job: the test step has an if:, it must run in every shard" if sc.size == 1 && sc[0].key?("if")
    bad << "sanitizer job: the name #{sj["name"].inspect} does not say shard of #{n}" unless sj["name"] == "linux-sanitizers (${{ matrix.shard }}/#{n})"
    bad << "sanitizer job: timeout-minutes is #{sj["timeout-minutes"].inspect}, expected 60" unless sj["timeout-minutes"] == 60
    # The job counts: nothing lets a failing shard pass, and the release waits for both shards.
    bad << "sanitizer job: continue-on-error is set on the job or on a step" if sj.key?("continue-on-error") || sj["steps"].any? { |s| s.key?("continue-on-error") }
    bad << "the pack job does not need linux-sanitizers" unless Array(y["jobs"]["pack"]["needs"]).include?("linux-sanitizers")
    cache = sj["steps"].select { |s| s["uses"].to_s.include?("ccache-action") }
    bad << "sanitizer job: the compiler cache must be saved by shard 1 only (save: ${{ matrix.shard == 1 }})" unless cache.size == 1 && cache[0]["with"].to_h["save"].to_s.delete(" ") == "${{matrix.shard==1}}"
    rt = File.readlines("scripts/ci/run-tests.sh").reject { |l| l.strip.start_with?("#") }.join
    bad << "run-tests.sh: the smoke case must set -LE slow (once) and call check-tiers.sh" unless rt =~ /^\s*smoke\)[^\n]*check-tiers\.sh[^\n]*label=\(-LE slow\)/ && rt.scan(/-LE slow/).size == 1
    bad << "run-tests.sh: the slow case must set -L slow (once)" unless rt =~ /^\s*slow\)[^\n]*label=\(-L slow\)/ && rt.scan(/(^|[ (])-L slow/).size == 1
    ct = rt.lines.select { |l| l.include?("ctest ") && !l.strip.start_with?("#") }
    bad << "run-tests.sh: every ctest call must take \"${label[@]}\" (#{ct.size} calls)" unless ct.size == 2 && ct.all? { |l| l.include?("\"${label[@]}\"") }
    st = File.readlines("scripts/ci/sanitizer-tests.sh").reject { |l| l.strip.start_with?("#") }.join
    bad << "sanitizer-tests.sh: -LE slow must appear once, only as tier_args when TESTS is smoke" unless st.scan(/-LE slow/).size == 1 && st.include?("[[ \"$TESTS\" == smoke ]] && tier_args=(-LE slow)")
    bad << "sanitizer-tests.sh: ctest does not use tier_args, or runs -L slow" unless st.include?("\"${tier_args[@]}\"") && st !~ /(^|[ ])-L slow/
    Dir["scripts/ci/*.sh"].sort.each do |f|
      next if %w[run-tests.sh sanitizer-tests.sh].include?(File.basename(f))
      File.readlines(f).each { |l| bad << "#{f}: runs ctest outside run-tests.sh and sanitizer-tests.sh" if !l.strip.start_with?("#") && l.include?("ctest") }
    end
    puts bad' 2>&1)
  if [[ -z $tier_report ]]; then
    ok "CI tiers: build job = one always-run smoke step (-LE slow) + one slow step (-L slow) only with tests=full, through scripts/ci/run-tests.sh; sanitizer job takes the tier from the plan and runs as two shards, 60 minutes each"
  else
    fail "CI tiers: $tier_report"
  fi
fi

# resources/release/IDENTITY.txt and IDENTITY-BSIDE.txt (what the release packer expects of a bundle of each
# product) must agree with the juce_add_plugin block of the product in CMakeLists.txt: the bundle identifier,
# and the manufacturer and plugin code that JUCE turns into the class IDs' last 8 bytes. Each file holds the
# bundle identifier and exactly two class IDs.
check_identity() { # <identity file> <CMake target of the plugin>
  local file=$1 target=$2 block mcode pcode bid hex id_ok=1 cid_n=0 got want
  block=$(awk -v t="juce_add_plugin($target" 'index($0, t) { f = 1 } f { print } f && /\)[[:space:]]*$/ { exit }' CMakeLists.txt)
  mcode=$(printf '%s\n' "$block" | sed -n 's/^[[:space:]]*PLUGIN_MANUFACTURER_CODE[[:space:]]*\([A-Za-z0-9]*\).*/\1/p' | head -n 1)
  pcode=$(printf '%s\n' "$block" | sed -n 's/^[[:space:]]*PLUGIN_CODE[[:space:]]*\([A-Za-z0-9]*\).*/\1/p' | head -n 1)
  bid=$(printf '%s\n' "$block" | sed -n 's/^[[:space:]]*BUNDLE_ID[[:space:]]*"\([^"]*\)".*/\1/p' | head -n 1)
  hex=$(printf '%s%s' "$mcode" "$pcode" | od -An -tx1 | tr -d ' \n' | tr 'a-f' 'A-F')
  [[ -f $file && -n $bid && ${#hex} -eq 16 ]] || id_ok=0
  [[ $id_ok -eq 1 && $(sed -n 's/^bundle-id=//p' "$file") == "$bid" ]] || id_ok=0
  if [[ $id_ok -eq 1 ]]; then
    # The whole class IDs: JUCE's two fixed first halves (processor, controller; as in every built moduleinfo.json)
    # followed by the manufacturer and plugin code.
    got=$(sed -n 's/^cid=//p' "$file" | sort | tr '\n' ' ')
    want=$(printf '%s\n' "ABCDEF019182FAEB$hex" "ABCDEF011234ABCD$hex" | sort | tr '\n' ' ')
    cid_n=$(sed -n 's/^cid=//p' "$file" | grep -c '' || true)
    [[ $got == "$want" ]] || id_ok=0
  fi
  if [[ $id_ok -eq 1 ]]; then ok "$file agrees with CMakeLists.txt ($target: bundle id $bid, plugin code $mcode$pcode)"
  else fail "$file disagrees with CMakeLists.txt ($target: bundle id '$bid', codes '$mcode$pcode' = $hex, $cid_n class ID(s))"; fi
}
check_identity resources/release/IDENTITY.txt VintageSynth
check_identity resources/release/IDENTITY-BSIDE.txt BSide
# The two products must not share an identity.
if [[ -f resources/release/IDENTITY.txt && -f resources/release/IDENTITY-BSIDE.txt ]]; then
  shared=$(sed -n -E 's/^(bundle-id|cid)=//p' resources/release/IDENTITY.txt resources/release/IDENTITY-BSIDE.txt | sort | uniq -d)
  if [[ -z $shared ]]; then ok "the two identity files share no bundle identifier and no class ID"
  else fail "the two identity files share: $shared"; fi
fi

# The folder of saved sounds that each INSTALL.txt names for uninstalling (SOUNDS in set_product of the packer)
# is the product's own kPresetProductFolder (<Documents>/Exitium/<folder>).
v_hdr=$(sed -n 's/.*kPresetProductFolder = "\([^"]*\)".*/\1/p' source/vintage/presets/VintagePresets.h)
b_hdr=$(sed -n 's/.*kPresetProductFolder = "\([^"]*\)".*/\1/p' source/bside/presets/BSidePresets.h)
pk_all=$(sed -n 's/^[[:space:]]*SOUNDS="\([^"]*\)"; OTHER_SOUNDS=.*/\1/p' scripts/package-release.sh)
v_pk=$(printf '%s\n' "$pk_all" | sed -n 1p); b_pk=$(printf '%s\n' "$pk_all" | sed -n 2p)
if [[ -n $v_hdr && -n $b_hdr && $v_pk == "$v_hdr" && $b_pk == "$b_hdr" ]]; then ok "the uninstall folders of the INSTALL texts (Exitium/$v_hdr, Exitium/$b_hdr) are the products' kPresetProductFolder"
else fail "the uninstall folders in scripts/package-release.sh ('$v_pk', '$b_pk') differ from kPresetProductFolder ('$v_hdr', '$b_hdr')"; fi

# A release run builds both plugins (docs/architecture.md 10.2). What this checks, exactly: no workflow file
# contains the text VS_BUILD_BSIDE or RELEASE_BUILD at all, and no step or job whose own text (name, uses, with,
# run, env; for a job also its name and needs) mentions B-Side (bside, B-Side, BUNDLE_BSIDE) has an `if:` that
# reads `inputs.release`. What it does NOT catch: a skip written another way (a shell test inside `run:`, a
# matrix exclude, a condition on needs.plan.outputs.release), or an `if:` on a step that treats both plugins in
# one loop; the self-review of the workflow against 10.2 covers those.
bad=$(grep -n -E 'VS_BUILD_BSIDE|RELEASE_BUILD' .github/workflows/*.yml || true)
if [[ -z $bad ]]; then ok "no workflow mentions VS_BUILD_BSIDE or RELEASE_BUILD"
else fail "a workflow still switches B-Side off or skips a step in a release run: $(echo "$bad" | head -n 3 | tr '\n' '|')"; fi
if command -v ruby >/dev/null 2>&1; then
  skip_report=$(ruby -ryaml -e '
    bad = []
    Dir[".github/workflows/*.yml"].sort.each do |f|
      (YAML.load_file(f)["jobs"] || {}).each do |jn, j|
        if j["if"].to_s.include?("inputs.release") && (jn + j.reject { |k, _| k == "steps" }.to_s).match?(/bside|b-side/i)
          bad << "#{f}: job #{jn}"
        end
        (j["steps"] || []).each do |st|
          bad << "#{f}: job #{jn}, step #{st["name"] || st["uses"]}" if st["if"].to_s.include?("inputs.release") && st.to_s.match?(/bside|b-side/i)
        end
      end
    end
    puts bad' 2>&1)
  if [[ -z $skip_report ]]; then ok "no step or job that mentions B-Side has an if: on inputs.release"
  else fail "release-only condition on a B-Side step: $skip_report"; fi
fi

# The shard selection of the sanitizer job (T-31) and the bundle merge check (T-19), on made-up inputs.
for t in test-sanitizer-shards test-merge-bundles; do
  if "scripts/preflight/$t.sh" >"$tmp/selftest" 2>&1; then
    ok "$t.sh passes ($(grep -c ': ok:' "$tmp/selftest") cases)"
  else
    fail "$t.sh: $(grep FAIL "$tmp/selftest" | head -n 2 | tr '\n' ' ')"
  fi
done

# 4. Source layout -----------------------------------------------------------------------------
# source/common/ is shared by every instrument and must not depend on one: no include of
# "vintage/...", "bside/..." (or any other instrument directory) from it. The pathspec covers every
# subdirectory, the shared processor skeleton source/common/shell/ included. The two instruments
# never include each other either (source/vintage <-> source/bside). The directories that are JUCE-free
# today stay so (common/engine too, except Oversampler.h, which wraps juce::dsp). No two tracked
# files may differ only by case (macOS is case-insensitive, Linux is not).
bad=$(git grep -n --untracked -E '#[[:space:]]*include[[:space:]]*[<"](vintage|bside|chip)/' -- 'source/common/*' || true)
if [[ -n $bad ]]; then
  fail "source/common includes an instrument directory:"; echo "$bad" >&2
else
  ok "source/common (incl. shell/) does not include anything from an instrument directory"
fi
bad=$(git grep -n --untracked -E '#[[:space:]]*include[[:space:]]*[<"]bside/' -- 'source/vintage/*' 'tests/dsp_unit/*' 'tests/integration/*' 'tests/preset_unit/*' || true)
bad2=$(git grep -n --untracked -E '#[[:space:]]*include[[:space:]]*[<"]vintage/' -- 'source/bside/*' 'tests/bside/*' || true)
if [[ -n $bad || -n $bad2 ]]; then
  fail "the two instruments include each other (Vintage <-> B-Side):"; echo "$bad$bad2" >&2
else
  ok "source/vintage and source/bside (and their tests) include nothing from each other"
fi
bad=$(git grep -n --untracked -iE '#[[:space:]]*include[[:space:]]*[<"]juce' -- \
        'source/common/dsp/*' 'source/common/fx/*' 'source/common/seq/*' 'source/vintage/dsp/*' \
        'source/common/engine/*' ':!source/common/engine/Oversampler.h' \
        'source/common/ui/models/*' 'source/common/shell/EditorState.h' \
        'source/bside/chip/*' 'source/bside/text/*' 'source/bside/program/*' 'source/bside/trace/*' \
        'source/bside/ui/models/*' 'source/bside/ui/TableDrafts.h' 'source/bside/engine/HostMapping.h' || true)
if [[ -n $bad ]]; then
  fail "JUCE include in a directory that is JUCE-free by design:"; echo "$bad" >&2
else
  ok "the JUCE-free directories (common dsp/fx/seq/engine incl. UiFeed.h, ui/models, shell/EditorState.h, vintage dsp, bside chip/text/program/trace, bside ui/models + ui/TableDrafts.h + engine/HostMapping.h) include no JUCE header"
fi
# MSVC deprecates std::getenv and std::fopen (C4996) and our warnings are errors there; macOS and Linux
# never show it, so this Mac must (docs/engineering-notes.md). The one allowed use is tests/support/Env.h.
bad=$(git grep -n --untracked -E '(^|[^_[:alnum:]])(getenv|fopen)[[:space:]]*\(' -- \
        'source/*' 'tests/*' 'tools/*' ':!tests/support/Env.h' || true)
if [[ -n $bad ]]; then
  fail "getenv or fopen (a Windows build error, C4996; use juce::SystemStats / juce::File or tests/support/Env.h):"; echo "$bad" >&2
else
  ok "no getenv or fopen outside tests/support/Env.h"
fi
# No statement straight after Catch2's FAIL: MSVC reports it as unreachable (C4702), an error in the Windows builds
# that Clang and GCC never show (docs/engineering-notes.md). The self-test proves the check can fail.
if command -v python3 >/dev/null 2>&1; then
  grep -zE '^tests/.*\.(cpp|h)$' "$tmp/files" > "$tmp/test-sources"
  if python3 scripts/preflight/check-after-fail.py < "$tmp/test-sources" >"$tmp/afterfail" 2>&1; then
    ok "no statement straight after Catch2 FAIL in the test sources (MSVC C4702)"
  else
    fail "a statement straight after FAIL (...) can be unreachable for MSVC, C4702 (set a result, FAIL under an if, return once):"; cat "$tmp/afterfail" >&2
  fi
  if scripts/preflight/test-after-fail.sh >"$tmp/selftest" 2>&1; then
    ok "FAIL-statement check self-test passes ($(grep -c ': ok:' "$tmp/selftest") cases)"
  else
    fail "FAIL-statement check self-test: $(grep FAIL "$tmp/selftest" | head -n 2 | tr '\n' ' ')"
  fi
else
  fail "python3 not found: the FAIL-statement check (T-30) did not run"
fi
dups=$(tr '\0' '\n' < "$tmp/files" | tr 'A-Z' 'a-z' | sort | uniq -d)
if [[ -n $dups ]]; then
  fail "file names that differ only by case: $(echo "$dups" | tr '\n' ' ')"
else
  ok "no two files differ only by case"
fi
# No Python bytecode under version control (it embeds the developer's absolute paths). The owner
# keeps `__pycache__/` in the git-ignore file; this is the gate behind it.
bad=$(git ls-files | grep -E '(^|/)__pycache__/|\.py[co]$' || true)
if [[ -n $bad ]]; then
  fail "Python bytecode is tracked:"; echo "$bad" >&2
else
  ok "no tracked Python bytecode (__pycache__, .pyc, .pyo)"
fi
# No absolute home path in any tracked file. One `git grep -a` pass covers text and binary files;
# LC_ALL=C keeps it byte-wise (in a UTF-8 locale git grep skips files with invalid sequences).
# External submodules are not searched (git grep does not descend into them). No exceptions are
# needed: no legitimate documentation placeholder uses such a path. The first letter of each
# directory name is a bracket class so that this script does not match its own pattern.
bad=$(LC_ALL=C git grep -a -l -E '/[U]sers/[^/[:space:]]+/|C:\\[U]sers\\[^\\[:space:]]+\\|/[h]ome/[^/[:space:]]+/' -- . || true)
if [[ -n $bad ]]; then
  fail "absolute home path in tracked files (a developer's machine path):"; echo "$bad" >&2
else
  ok "no absolute home paths (macOS, Windows, Linux user directories) in tracked files"
fi

# 5. Shell scripts -----------------------------------------------------------------------------
sh_n=0
while IFS= read -r -d '' f; do
  case $f in *.sh) ;; *) continue ;; esac
  sh_n=$((sh_n + 1))
  first_line=$(head -n 1 "$f")
  case $first_line in *bash*) sh_cmd=bash ;; *) sh_cmd="sh" ;; esac
  "$sh_cmd" -n "$f" 2>"$tmp/err" || fail "$sh_cmd -n $f: $(head -n 1 "$tmp/err")"
  if command -v shellcheck >/dev/null 2>&1; then
    shellcheck -S error "$f" >"$tmp/err" 2>&1 || fail "shellcheck $f: $(head -n 3 "$tmp/err" | tr '\n' ' ')"
  fi
done < "$tmp/files"
ok "$sh_n shell scripts pass the syntax check"

# 6. pluginval wrapper decision logic ----------------------------------------------------------
if sh scripts/linux-check/pluginval-run-selftest.sh >"$tmp/pv-selftest" 2>&1; then
  ok "pluginval-run.sh self-test ($(grep -c '^ok ' "$tmp/pv-selftest") cases)"
else
  fail "pluginval-run-selftest.sh: $(grep -E '^FAIL' "$tmp/pv-selftest" | head -n 3 | tr '\n' ' ')"
fi

if [[ $fails -gt 0 ]]; then
  echo "docs-check: $fails check(s) FAILED" >&2
  exit 1
fi
echo "docs-check: all checks passed"
