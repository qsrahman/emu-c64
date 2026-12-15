#!/bin/sh
# Configures and builds the C core. Usage: build-core.sh [macos-debug|macos-release|macos-asan|macos-tsan]
set -eu
cd "$(dirname "$0")/.."
preset=${1:-macos-debug}
cmake --preset "$preset"
cmake --build --preset "$preset"
