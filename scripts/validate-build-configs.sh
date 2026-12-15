#!/bin/sh
# Fails if the CMake and SwiftPM builds of the C core could differ: C standard, defines, include
# paths, or the set of compiled sources, for the CPU library and the core on top of it.
set -eu
cd "$(dirname "$0")/.."
core=Packages/C64Core/Sources/C64Core
fail() {
    echo "validate-build-configs: $1" >&2
    exit 1
}

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# Ask SwiftPM for what it will actually build rather than grepping the manifest. $1 is a package
# directory, $2 the dependencies its single target must have (comma separated) and $3 the
# target's settings as SwiftPM reports them.
check_manifest() {
    swift package --package-path "$1" dump-package >"$tmp/package.json"
    python3 - "$tmp/package.json" "$2" "$3" <<'PY' || fail "$1/Package.swift differs from its CMake target"
import json, sys
package = json.load(open(sys.argv[1]))
[target] = package["targets"]
dependencies = [d["product"][0] for d in target["dependencies"]]
settings = [s["kind"] for s in target["settings"]]
ok = (package["cLanguageStandard"] == "c17"
      and not target.get("sources") and not target.get("exclude")
      and not target.get("publicHeadersPath")
      and dependencies == [d for d in sys.argv[2].split(",") if d]
      and settings == json.loads(sys.argv[3]))
sys.exit(0 if ok else 1)
PY
}
check_manifest Packages/M6502 "" '[]'
check_manifest Packages/C64Core M6502 '[{"headerSearchPath": {"_0": "."}}]'

# CMake must compile exactly the .c files of each package, as C17 with the include paths SwiftPM
# derives (the target's own include directory, its header search path and its dependencies').
cmake -S . -B "$tmp/build" >/dev/null
check_sources() {
    find "$PWD/$1" -name '*.c' | sort >"$tmp/on-disk"
    python3 - "$tmp/build/compile_commands.json" "$PWD/$1" "$2" >"$tmp/in-cmake" <<'PY' ||
import json, shlex, sys
sources = sys.argv[2]
wanted = {sources + "/include"} | {p for p in sys.argv[3].split(":") if p}
entries = [e for e in json.load(open(sys.argv[1])) if e["file"].startswith(sources + "/")]
for entry in entries:
    words = shlex.split(entry["command"])
    includes = {w[2:] for w in words if w.startswith("-I")}
    # SwiftPM gets no defines or other include paths from Package.swift, so CMake may not either.
    extra = [w for w in words if w.startswith(("-D", "-U", "-f", "-i"))
             and not w.startswith("-isysroot")]
    if "-std=c17" not in words or includes != wanted or extra:
        print(f"{entry['file']}: {extra or sorted(includes)}", file=sys.stderr)
        sys.exit(1)
print("\n".join(sorted(e["file"] for e in entries)))
PY
        fail "CMake compiles $1 with a different standard, defines, flags or include paths"
    diff "$tmp/on-disk" "$tmp/in-cmake" || fail "CMake does not compile exactly the .c files in $1"
}
m6502=Packages/M6502/Sources/M6502
check_sources "$m6502" ""
check_sources "$core" "$PWD/$core:$PWD/$m6502/include"
version=$(sed -n 's/^#define C64_CORE_VERSION "\(.*\)"$/\1/p' $core/include/C64Core.h)
marketing=$(sed -n 's/.*MARKETING_VERSION = \(.*\);$/\1/p' macos/EmuC64.xcodeproj/project.pbxproj | sort -u)
[ -n "$version" ] && [ "$version" = "$marketing" ] ||
    fail "the app's MARKETING_VERSION ($marketing) is not the core's version ($version)"
echo "validate-build-configs: CMake and SwiftPM agree"
