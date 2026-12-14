#!/bin/sh
# Fails if the CMake and SwiftPM builds of the C core could differ: C standard, header search
# path, or the set of compiled sources.
set -eu
cd "$(dirname "$0")/.."
core=Packages/C64Core/Sources/C64Core
manifest=Packages/C64Core/Package.swift
fail() {
    echo "validate-build-configs: $1" >&2
    exit 1
}

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# Ask SwiftPM for what it will actually build rather than grepping the manifest.
swift package --package-path Packages/C64Core dump-package >"$tmp/package.json"
python3 - "$tmp/package.json" <<'PY' || fail "$manifest differs from the CMake target"
import json, sys
package = json.load(open(sys.argv[1]))
[target] = package["targets"]
search = [s["kind"] for s in target["settings"]]
ok = (package["cLanguageStandard"] == "c17"
      and not target.get("sources") and not target.get("exclude")
      and search == [{"headerSearchPath": {"_0": "."}}])
sys.exit(0 if ok else 1)
PY

cmake -S . -B "$tmp/build" >/dev/null
find "$PWD/$core" -name '*.c' | sort >"$tmp/on-disk"
python3 - "$tmp/build/compile_commands.json" "$PWD/$core" >"$tmp/in-cmake" <<'PY' ||
import json, sys
entries = [e for e in json.load(open(sys.argv[1])) if e["file"].startswith(sys.argv[2] + "/")]
if not all("-std=c17" in e["command"].split() for e in entries):
    sys.exit(1)
print("\n".join(sorted(e["file"] for e in entries)))
PY
    fail "CMake does not compile the core with -std=c17"
diff "$tmp/on-disk" "$tmp/in-cmake" || fail "CMake does not compile exactly the .c files in $core"
echo "validate-build-configs: CMake and SwiftPM agree"
