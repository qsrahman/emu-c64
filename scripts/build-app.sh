#!/bin/sh
# Builds the Release app and its disk image: build/app/Emu C64.app and build/EmuC64.dmg.
# The build number is the commit count, so a build from a clean tree can be traced to its commit.
set -eu
cd "$(dirname "$0")/.."

version=$(sed -n 's/^#define C64_CORE_VERSION "\(.*\)"$/\1/p' \
    Packages/C64Core/Sources/C64Core/include/C64Core.h)
number=$(git rev-list --count HEAD)
if [ -n "$(git status --porcelain)" ]; then
    echo "build-app: warning: uncommitted changes, so build $number matches no commit" >&2
fi

mkdir -p build
if ! xcodebuild -project macos/EmuC64.xcodeproj -scheme EmuC64 -configuration Release \
    -destination 'generic/platform=macOS' -derivedDataPath build/xcode \
    CURRENT_PROJECT_VERSION="$number" build >build/xcode-release.log 2>&1; then
    grep 'error:' build/xcode-release.log >&2 || true
    echo "build-app: the build failed; see build/xcode-release.log" >&2
    exit 1
fi

built="build/xcode/Build/Products/Release/Emu C64.app"
rm -rf "build/app/Emu C64.app" "build/dmg/Emu C64.app"
mkdir -p build/app build/dmg
ditto "$built" "build/app/Emu C64.app"
ditto "$built" "build/dmg/Emu C64.app"
codesign --verify --deep --strict "build/app/Emu C64.app"
[ -L build/dmg/Applications ] || ln -s /Applications build/dmg/Applications
hdiutil create -volname "Emu C64" -srcfolder build/dmg -ov -format UDZO -quiet build/EmuC64.dmg
hdiutil verify -quiet build/EmuC64.dmg

# Keep Finder from offering these copies for C64 files.
lsregister=/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister
for copy in "$built" "build/app/Emu C64.app" "build/dmg/Emu C64.app"; do
    "$lsregister" -u "$PWD/$copy" >/dev/null 2>&1 || true
done

echo "build-app: Emu C64 $version ($number) in build/app and build/EmuC64.dmg"
