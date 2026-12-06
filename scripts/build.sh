#!/usr/bin/env bash
# Build ChatbotNX (.nro) with the devkitPro / libnx toolchain.
#
# Run this from the devkitPro MSYS2 shell, where /opt/devkitpro is mounted:
#   ./scripts/build.sh          # incremental build
#   ./scripts/build.sh clean    # clean
#   ./scripts/build.sh -j4      # parallel build
#
# DEVKITPRO defaults to /opt/devkitpro; override it if your install differs.
set -euo pipefail

: "${DEVKITPRO:=/opt/devkitpro}"
export DEVKITPRO

if [ ! -d "$DEVKITPRO" ]; then
    echo "error: DEVKITPRO ($DEVKITPRO) not found — run from the devkitPro shell." >&2
    exit 1
fi

cd "$(dirname "$0")/.."
exec make "$@"
