#!/bin/bash
# Replaces the copies in 3rdparty/ with the versions named here, then lists what changed:
#   tools/update-3rdparty.sh [md4c tag] [qlitehtml commit]
# litehtml comes at the commit qlitehtml's submodule names. Update 3rdparty/README.md after.
set -euo pipefail

MD4C_REF="${1:-v0.6.0}"
QLITEHTML_REF="${2:-master}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

git clone -q https://github.com/mity/md4c "$WORK/md4c"
git -C "$WORK/md4c" checkout -q "$MD4C_REF"
git clone -q https://code.qt.io/playground/qlitehtml.git "$WORK/qlitehtml"
git -C "$WORK/qlitehtml" checkout -q "$QLITEHTML_REF"
git -C "$WORK/qlitehtml" submodule -q update --init
L="$WORK/qlitehtml/src/3rdparty/litehtml"

T="$ROOT/3rdparty"
rm -rf "$T/md4c" "$T/qlitehtml" "$T/litehtml"
mkdir -p "$T/md4c" "$T/qlitehtml" "$T/litehtml/src/gumbo"

cp "$WORK/md4c/src/md4c.c" "$WORK/md4c/src/md4c.h" "$WORK/md4c/LICENSE.md" "$T/md4c/"
cp "$WORK"/qlitehtml/src/{container_qpainter.cpp,container_qpainter.h,container_qpainter_p.h,qlitehtml_global.h,qlitehtmlwidget.cpp,qlitehtmlwidget.h} "$T/qlitehtml/"
cp -r "$WORK/qlitehtml/LICENSES" "$T/qlitehtml/"
cp -r "$L/include" "$L/LICENSE" "$T/litehtml/"
cp "$L"/src/*.cpp "$L"/src/*.h "$T/litehtml/src/"
cp -r "$L"/src/gumbo/*.c "$L/src/gumbo/include" "$L/src/gumbo/visualc" "$L/src/gumbo/LICENSE" "$T/litehtml/src/gumbo/"

for p in "$T"/patches/*.patch; do
    patch -s -p1 -d "$T" < "$p"
done

echo "md4c       $(git -C "$WORK/md4c" describe --tags --always)"
echo "qlitehtml  $(git -C "$WORK/qlitehtml" log -1 --format='%h (%cs)')"
echo "litehtml   $(git -C "$L" log -1 --format='%h (%cs)')"
git -C "$ROOT" status --short -- 3rdparty | head -50
