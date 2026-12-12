#!/bin/bash
# SPDX-License-Identifier: CC0-1.0
# SPDX-FileCopyrightText: 2026 dogkeeper886

# Build Kdenlive from a clean start inside Rocky Linux 9, with the kdenlive-build skill's script.
# The libraries stay in $KDENLIVE_CI (default ~/kdenlive-ci), so only a changed one is built again.
set -eo pipefail
cd "$(dirname "$0")/.."
CACHE=${KDENLIVE_CI:-$HOME/kdenlive-ci}
CPUS=${CPUS:-4}
mkdir -p "$CACHE"

docker build -q -t kdenlive-builder -f cicd/Dockerfile .
docker run --rm --cpus="$CPUS" --user "$(id -u):$(id -g)" \
  -e HOME=/tmp -e JOBS="$CPUS" -e KDENLIVE_LOCAL=/kdenlive \
  -v "$PWD:/src" -v "$CACHE:/kdenlive" -w /src kdenlive-builder \
  bash -c 'b=.claude/skills/kdenlive-build/build.sh; rm -rf /kdenlive/build/kdenlive; $b libs && $b app'
