#!/bin/sh
# Copies the sources of the mos65xx library into Packages/M6502 and records which commit they are.
# Usage: scripts/sync-mos65xx.sh PATH_TO_MOS65XX
#
# Packages/M6502 holds a copy because the app's Swift package must contain its sources. Never edit
# the copy: change mos65xx, commit it there, and run this again. It refuses a mos65xx tree with
# uncommitted changes, so that the recorded commit is what was copied.
set -eu
cd "$(dirname "$0")/.."

fail() {
    echo "sync-mos65xx: $1" >&2
    exit 1
}

[ $# -eq 1 ] || fail "usage: scripts/sync-mos65xx.sh PATH_TO_MOS65XX"
source_dir=$1
git -C "$source_dir" rev-parse --git-dir >/dev/null 2>&1 || fail "$source_dir is not a git checkout"
[ -f "$source_dir/include/m6502.h" ] && [ -d "$source_dir/src" ] || fail "$source_dir is not mos65xx"
[ -z "$(git -C "$source_dir" status --porcelain)" ] || fail "mos65xx has uncommitted changes"

commit=$(git -C "$source_dir" rev-parse HEAD)
described=$(git -C "$source_dir" describe --tags --always)
package=Packages/M6502
dest=$package/Sources/M6502

# Everything under Sources/M6502 is replaced, so a file mos65xx drops does not linger.
rm -rf "$dest"
mkdir -p "$dest/include"
cp "$source_dir"/src/*.c "$source_dir"/src/*.h "$dest/"
cp "$source_dir/include/m6502.h" "$dest/include/"
cp "$source_dir/LICENSE" "$package/LICENSE"
printf '%s %s\n' "$commit" "$described" >"$package/MOS65XX_COMMIT"

echo "sync-mos65xx: copied mos65xx $described ($commit) into $package"
