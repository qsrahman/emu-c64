#!/bin/sh
# Fails if the CMake and SwiftPM builds of the C core could differ: C standard, defines, include
# paths, or the set of compiled sources.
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
      and not target.get("publicHeadersPath")
      and search == [{"headerSearchPath": {"_0": "."}}])
sys.exit(0 if ok else 1)
PY

cmake -S . -B "$tmp/build" >/dev/null
find "$PWD/$core" -name '*.c' | sort >"$tmp/on-disk"
python3 - "$tmp/build/compile_commands.json" "$PWD/$core" >"$tmp/in-cmake" <<'PY' ||
import json, shlex, sys
core = sys.argv[2]
entries = [e for e in json.load(open(sys.argv[1])) if e["file"].startswith(core + "/")]
for entry in entries:
    words = shlex.split(entry["command"])
    includes = {w[2:] for w in words if w.startswith("-I")}
    # SwiftPM gets no defines or other include paths from Package.swift, so CMake may not either.
    extra = [w for w in words if w.startswith(("-D", "-U", "-f", "-i"))
             and not w.startswith("-isysroot")]
    if "-std=c17" not in words or includes != {core, core + "/include"} or extra:
        print(f"{entry['file']}: {extra or sorted(includes)}", file=sys.stderr)
        sys.exit(1)
print("\n".join(sorted(e["file"] for e in entries)))
PY
    fail "CMake compiles the core with a different standard, defines, flags or include paths"
diff "$tmp/on-disk" "$tmp/in-cmake" || fail "CMake does not compile exactly the .c files in $core"
version=$(sed -n 's/^#define C64_CORE_VERSION "\(.*\)"$/\1/p' $core/include/C64Core.h)
marketing=$(sed -n 's/.*MARKETING_VERSION = \(.*\);$/\1/p' macos/EmuC64.xcodeproj/project.pbxproj | sort -u)
[ -n "$version" ] && [ "$version" = "$marketing" ] ||
    fail "the app's MARKETING_VERSION ($marketing) is not the core's version ($version)"
echo "validate-build-configs: CMake and SwiftPM agree"
