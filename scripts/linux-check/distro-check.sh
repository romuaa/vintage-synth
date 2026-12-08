#!/bin/sh
# Runs INSIDE a distribution container (started by the "linux-distros" job in
# .github/workflows/build.yml through scripts/ci/run-in-distro.sh, which mounts the working directory at /w).
#
#   distro-check.sh <pkg-manager: apt|dnf|pacman|none> <expect: pass|fail> "<runtime packages>" <bundle dir>...
#
# One container per distribution checks every bundle given (both plugins): the packages are installed
# once. For each bundle:
# pass: print glibc and the `ldd` of the plugin binary (fail on "not found"), run pluginval
#       (strictness 10, no GUI tests) under xvfb, through pluginval-run.sh (gdb; accepts one known
#       teardown crash of pluginval 1.0.4, see that script). gdb is in the package list of each entry.
# fail: the negative test (runs pluginval directly, not through the wrapper: there is no gdb in that
#       container, and the wrapper could only accept a crash after all tests had completed, which
#       cannot happen when nothing loads). The distribution is older than the documented glibc floor, so the
#       plugin must fail to load with a "GLIBC_x.y not found" error; the check succeeds only
#       if it does, and fails if the plugin unexpectedly loads.
# The exit status is 0 only if every bundle passed its check; a failing bundle does not stop the others.
set -u
pm=$1 expect=$2 pkgs=$3
shift 3
[ $# -ge 1 ] || { echo "usage: distro-check.sh <pm> <expect> <packages> <bundle>..."; exit 2; }
pluginval=/w/pluginval

echo "::group::distribution"
. /etc/os-release && echo "$PRETTY_NAME"
ldd --version | head -n 1
echo "::endgroup::"

echo "::group::install runtime packages ($pm)"
case $pm in
  apt)    export DEBIAN_FRONTEND=noninteractive
          apt-get update -qq && apt-get install -y -qq --no-install-recommends $pkgs >/dev/null || exit 1 ;;
  dnf)    dnf -y -q --setopt=install_weak_deps=False install $pkgs || exit 1 ;;
  pacman) pacman -Syu --noconfirm --needed $pkgs >/dev/null || exit 1 ;;
  none)   ;;
  *)      echo "unknown package manager $pm"; exit 2 ;;
esac
echo "::endgroup::"

# check_bundle <bundle dir>: 0 = the expectation holds for this bundle.
check_bundle() {
  bundle=$1
  echo "=== $bundle"
  so=$(ls "$bundle"/Contents/x86_64-linux/*.so 2>/dev/null | head -n 1)
  [ -n "$so" ] || { echo "no plugin binary under $bundle/Contents/x86_64-linux"; return 1; }

  echo "::group::ldd of the plugin"
  ldd "$so" 2>&1 | tee /tmp/ldd.txt
  echo "::endgroup::"

  if [ "$expect" = fail ]; then
    # Negative test: documented floor is glibc 2.35. The loader must refuse the plugin.
    if grep -Eq "version .GLIBC_[0-9.]+. not found" /tmp/ldd.txt; then
      echo "EXPECTED FAILURE: the plugin needs a newer glibc than this distribution provides."
    else
      echo "UNEXPECTED: the plugin has no glibc requirement above this distribution; the documented floor is wrong."
      return 1
    fi
    # pluginval itself may not even start here; either way it must not pass.
    # TODO: enable editor tests when the custom editor (M7) is merged and a display is available on the runner.
    if "$pluginval" --strictness-level 10 --validate-in-process --skip-gui-tests "$bundle" >/tmp/pv.txt 2>&1; then
      echo "UNEXPECTED: pluginval passed on a distribution below the floor."
      tail -n 20 /tmp/pv.txt
      return 1
    fi
    tail -n 5 /tmp/pv.txt
    echo "pluginval failed as expected."
    return 0
  fi

  if grep -q "not found" /tmp/ldd.txt; then
    echo "ldd reports unresolved dependencies (see above)."
    return 1
  fi

  echo "::group::ldd of pluginval"
  ldd "$pluginval" 2>&1 | grep -i "not found" && echo "pluginval itself is missing libraries (add them to the matrix entry)"
  echo "::endgroup::"

  # TODO: enable editor tests when the custom editor (M7) is merged and a display is available on the runner.
  xvfb-run -a sh "$(dirname "$0")/pluginval-run.sh" "$pluginval" --strictness-level 10 --validate-in-process --skip-gui-tests "$bundle"
}

status=0
for b in "$@"; do
  check_bundle "$b" || { echo "FAILED: $b"; status=1; }
done
exit $status
