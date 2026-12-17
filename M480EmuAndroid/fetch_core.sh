#!/bin/bash
# Downloads libretro gpSP at the pinned commit and applies the M480 mapper patch.
#   ./fetch_core.sh [DEST]     (default: app/src/main/cpp/gpsp)
set -e
ROOT=$(cd "$(dirname "$0")" && pwd)
DEST=${1:-$ROOT/app/src/main/cpp/gpsp}
COMMIT=$(cat "$ROOT/core/gpsp.commit")
if [ -f "$DEST/.m480_patched" ] && [ "$(cat "$DEST/.m480_patched")" = "$COMMIT $(md5sum < "$ROOT/core/gpsp-m480.patch")" ]; then
  echo "gpSP already prepared in $DEST"; exit 0
fi
rm -rf "$DEST"
git init -q "$DEST"
git -C "$DEST" remote add origin https://github.com/libretro/gpsp
git -C "$DEST" fetch -q --depth 1 origin "$COMMIT"
git -C "$DEST" checkout -q FETCH_HEAD
(cd "$DEST" && patch -p1 < "$ROOT/core/gpsp-m480.patch")
echo "$COMMIT $(md5sum < "$ROOT/core/gpsp-m480.patch")" > "$DEST/.m480_patched"
echo "gpSP $COMMIT + M480 mapper ready in $DEST"
