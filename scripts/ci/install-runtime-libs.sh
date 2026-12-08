#!/usr/bin/env bash
# The zip-smoke job on Linux: the runtime libraries (and xvfb) that host_smoke needs on a clean runner.
# Needs sudo.
set -euo pipefail
sudo apt-get update
sudo apt-get install -y --no-install-recommends libasound2 libfreetype6 libfontconfig1 libx11-6 libxext6 \
  libxrandr2 libxinerama1 libxcursor1 libxrender1 libxcomposite1 libxi6 xvfb xauth
