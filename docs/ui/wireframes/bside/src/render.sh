#!/usr/bin/env bash
# Renders every page source in this folder (NN-name.html) to ../NN-name.png at 1600 x 884, the size
# of Vintage's wireframes, with a headless Chrome. No installation: it uses the browser that is
# already on the machine. Set CHROME to the browser's executable if it is not in the default place.
#
#   docs/ui/wireframes/bside/src/render.sh            # all pages
#   docs/ui/wireframes/bside/src/render.sh 03a-*.html # some pages
set -euo pipefail

src=$(cd -P "$(dirname "$0")" && pwd)
out=$(cd -P "$src/.." && pwd)
chrome=${CHROME:-"/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"}
if [[ ! -x $chrome ]]; then
  echo "render.sh: no browser at '$chrome'; set CHROME to a Chrome or Chromium executable" >&2
  exit 2
fi

profile=$(mktemp -d "${TMPDIR:-/tmp}/bside-wire.XXXXXX")
trap 'rm -rf "$profile"' EXIT

cd "$src"
if [[ $# -gt 0 ]]; then files=("$@"); else files=([0-9]*.html); fi
for f in "${files[@]}"; do
  name=$(basename "$f" .html)
  "$chrome" --headless=new --disable-gpu --hide-scrollbars --force-device-scale-factor=1 \
    --user-data-dir="$profile" --window-size=1600,884 --virtual-time-budget=2000 \
    --screenshot="$out/$name.png" "file://$src/$f" >/dev/null 2>&1
  echo "render.sh: $name.png"
done
