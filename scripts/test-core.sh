#!/bin/sh
# Builds and tests the C core. Usage: test-core.sh [macos-debug|macos-release|macos-asan|macos-tsan]
set -eu
cd "$(dirname "$0")/.."
preset=${1:-macos-debug}
scripts/build-core.sh "$preset"
ctest --preset "$preset"
