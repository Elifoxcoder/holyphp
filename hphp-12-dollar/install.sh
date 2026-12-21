#!/usr/bin/env bash
# Run once as root on a clean Ubuntu 24.04 benchmark box.
set -euo pipefail

apt-get update
apt-get install -y --no-install-recommends \
  build-essential \
  ca-certificates \
  curl \
  python3 \
  unzip \
  libsqlite3-dev
