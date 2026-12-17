#!/bin/sh
# gpSP 소스를 고정 커밋으로 받아 M480 확장 롬 매퍼 패치를 넣는다.
#   ./fetch_core.sh <받을 폴더>
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
DEST=${1:-$HERE/../build/gpsp}
COMMIT=$(cat "$HERE/gpsp.commit")
if [ ! -d "$DEST/.git" ]; then
  git clone -q https://github.com/libretro/gpsp.git "$DEST"
fi
cd "$DEST"
git checkout -q -f "$COMMIT"
git clean -qfd
git apply "$HERE/gpsp-ios.patch"
echo "gpSP $COMMIT + gpsp-ios.patch -> $DEST"
