#!/usr/bin/env bash
# Linux rows: the binary of each plugin must depend only on glibc and the usual system libraries (the C++
# runtime is linked statically); report the oldest glibc it can run on. Run from the workspace root after the build.
#
#   check-linux-bundle.sh <arch dir>      x86_64-linux | aarch64-linux (the matrix row's arch_dir)
#
# Environment (workflow-level `env:` of build.yml): BUNDLE_VINTAGE, BUNDLE_BSIDE.
set -euo pipefail
arch_dir=${1:?usage: check-linux-bundle.sh <arch dir>}
pairs=("VintageSynth|$BUNDLE_VINTAGE" "BSide|$BUNDLE_BSIDE")
for pair in "${pairs[@]}"; do
  dir="build/${pair%%|*}_artefacts/Release/VST3/${pair#*|}/Contents/$arch_dir"
  echo "=== ${pair#*|}"
  so=$(ls "$dir"/*.so | head -n 1)
  test -f "$so"
  file "$so"
  ldd "$so"
  objdump -p "$so" | grep -E "NEEDED|SONAME"
  # Captured, then tested with an explicit exit: `! cmd | grep -q` can never fail a step under
  # `set -e` (the `!` exempts the pipeline), and a `grep -q` after a pipe dies of SIGPIPE.
  ldd_out=$(ldd "$so")
  if [[ "$ldd_out" == *"not found"* ]]; then echo "ERROR: ldd reports a missing library" >&2; exit 1; fi
  if [[ "$ldd_out" == *"libstdc++"* || "$ldd_out" == *"libgcc_s"* ]]; then
    echo "ERROR: the plugin depends on a shared libstdc++ or libgcc (they must be linked statically)" >&2; exit 1
  fi
  echo "Highest required glibc symbol version:"
  objdump -T "$so" | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -n 1
  echo "Highest required GLIBCXX symbol version (should be none, runtime is static):"
  objdump -T "$so" | grep -o 'GLIBCXX_[0-9.]*' | sort -uV | tail -n 1 || true
done
