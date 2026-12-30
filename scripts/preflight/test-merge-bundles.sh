#!/usr/bin/env bash
# Self-test of scripts/ci/merge-bundles.sh (T-19): small made-up bundle inputs in a temporary directory, for
# windows and linux. A complete input passes; each missing architecture folder of each plugin fails and is
# named with its plugin; on linux a folder without a .so fails. MERGE_BUNDLES=<script> runs another copy.
# Exit 0 = every case behaved as expected.
set -uo pipefail
here=$(cd -P "$(dirname "$0")" && pwd)
script=${MERGE_BUNDLES:-$here/../ci/merge-bundles.sh}
t=$(mktemp -d "${TMPDIR:-/tmp}/vs-merge-test.XXXXXX") || exit 1
trap 'rm -rf "${t:?}"' EXIT
fails=0
export BUNDLE_VINTAGE="Made Up One.vst3" BUNDLE_BSIDE="Made Up Two.vst3"
bad() { echo "merge self-test: FAIL: $1" >&2; fails=$((fails + 1)); }

# inputs: a complete set of the four downloaded artifacts of $platform in a new folder $d.
inputs() {
  local plugin
  d=$(mktemp -d "$t/case.XXXXXX") || exit 1
  for plugin in vintage bside; do
    mkdir -p "$d/$plugin-x64/Contents/$x64" "$d/$plugin-arm64/Contents/$arm" "$d/$plugin-x64/Contents/Resources"
    echo x > "$d/$plugin-x64/Contents/$x64/Made Up.$ext"
    echo x > "$d/$plugin-arm64/Contents/$arm/Made Up.$ext"
    echo x > "$d/$plugin-x64/Contents/Resources/moduleinfo.json"
  done
}
# expect LABEL pass|fail [TEXT the output must hold]: runs the script in $d.
expect() {
  local label=$1 want=$2 out rc
  out=$(cd "$d" && bash "$script" "$platform" 2>&1); rc=$?
  if { [[ $want == pass && $rc -eq 0 ]] || [[ $want == fail && $rc -ne 0 ]]; } && [[ $out == *"${3-}"* ]]; then
    echo "merge self-test: ok: $label ($want)"
  else
    bad "$label: expected $want naming '${3-}', got rc=$rc: $(echo "$out" | grep -v '^ *$' | tail -n 2 | tr '\n' ' ')"
  fi
}

for platform in windows linux; do
  if [[ $platform == windows ]]; then x64=x86_64-win arm=arm64-win ext=vst3; else x64=x86_64-linux arm=aarch64-linux ext=so; fi
  inputs
  expect "$platform: complete input" pass
  for merged in "merged-vintage/$BUNDLE_VINTAGE" "merged-bside/$BUNDLE_BSIDE"; do
    for f in "$x64/Made Up.$ext" "$arm/Made Up.$ext" "Resources/moduleinfo.json"; do
      [[ -f $d/$merged/Contents/$f ]] || bad "$platform: complete input: the output lacks $merged/Contents/$f"
    done
  done
  for plugin in vintage bside; do
    for side in x64 arm64; do
      if [[ $side == x64 ]]; then dir=$x64; else dir=$arm; fi
      inputs; rm -rf "${d:?}/${plugin:?}-${side:?}/Contents/${dir:?}"
      expect "$platform: $plugin without $dir" fail "$plugin: the folder Contents/$dir is missing"
      inputs; rm -rf "${d:?}/${plugin:?}-${side:?}"
      expect "$platform: $plugin without its whole $side input" fail "$plugin: the folder Contents/$dir is missing"
      if [[ $platform == linux ]]; then
        inputs; rm -f "${d:?}/${plugin:?}-${side:?}/Contents/${dir:?}/Made Up.so"
        echo x > "$d/$plugin-$side/Contents/$dir/readme.txt"
        expect "linux: $plugin with no .so in $dir" fail "$plugin: the folder Contents/$dir of "
      fi
    done
  done
done

if [[ $fails -gt 0 ]]; then
  echo "merge self-test: $fails case(s) FAILED" >&2
  exit 1
fi
echo "merge self-test: all cases passed"
