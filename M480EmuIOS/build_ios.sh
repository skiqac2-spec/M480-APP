#!/bin/bash
# iOS 앱 빌드 (macOS + Xcode 필요). Xcode 프로젝트 없이 clang 으로 바로 만든다.
#   ./build_ios.sh device      → build/M480GBA.ipa (서명 안 함, SideStore/AltStore 가 서명)
#   ./build_ios.sh simulator   → build/sim/M480GBA.app (시뮬레이터용, 임시 서명)
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
KIND=${1:-device}
MINOS=14.0
GPSP=$HERE/build/gpsp

if [ "$KIND" = device ]; then
  SDK=iphoneos; TARGET=arm64-apple-ios$MINOS; OUT=$HERE/build/device
else
  SIMARCH=$(uname -m)   # 인텔 맥 러너면 x86_64 시뮬레이터
  SDK=iphonesimulator; TARGET=$SIMARCH-apple-ios$MINOS-simulator; OUT=$HERE/build/sim
fi
SYSROOT=$(xcrun --sdk $SDK --show-sdk-path)
CC="xcrun --sdk $SDK clang -target $TARGET -isysroot $SYSROOT"
APP=$OUT/M480GBA.app
OBJ=$OUT/obj
rm -rf "$APP"; mkdir -p "$APP" "$OBJ"

[ -f "$GPSP/gba_memory.c" ] || "$HERE/core/fetch_core.sh" "$GPSP"
grep -q xrom_set_bank "$GPSP/gba_memory.c" || { echo "M480 매퍼 패치가 없습니다"; exit 1; }

# gpSP 소스 목록 (core/sources.mk 와 같게)
read_mk() {
  printf 'include %s\nprint:\n\t@echo $(%s)\n' "$HERE/core/sources.mk" "$1" | make -s -f - GPSP="$GPSP" print
}
SRCS=$(read_mk GPSP_SRCS)
DEFS=$(read_mk GPSP_DEFS)
INC=$(read_mk GPSP_INC)

CFLAGS="-O3 -fno-strict-aliasing -w $DEFS $INC -I$HERE/src -DIOS -DHAVE_POSIX_MEMALIGN"
pids=()
objs=()
for src in $SRCS "$HERE/src/emu_core.c"; do
  o=$OBJ/$(echo "${src#$HERE/}" | tr '/' '_').o
  objs+=("$o")
  case "$src" in
    *.cc) ( $CC $CFLAGS -std=c++11 -fno-rtti -fno-exceptions -c "$src" -o "$o" ) & ;;
    *.S)  ( cd "$GPSP" && $CC $CFLAGS -c "$src" -o "$o" ) & ;;
    *)    ( $CC $CFLAGS -std=gnu11 -c "$src" -o "$o" ) & ;;
  esac
  pids+=($!)
done
for m in "$HERE"/src/ios/*.m; do
  o=$OBJ/ios_$(basename "$m").o
  objs+=("$o")
  ( $CC -O2 -fobjc-arc -fmodules -Wall -Wno-unused-variable -I"$HERE/src" -I"$HERE/src/ios" -c "$m" -o "$o" ) &
  pids+=($!)
done
fail=0
for p in "${pids[@]}"; do wait "$p" || fail=1; done
[ $fail = 0 ] || { echo "컴파일 실패"; exit 1; }

xcrun --sdk $SDK clang++ -target $TARGET -isysroot "$SYSROOT" -o "$APP/M480GBA" "${objs[@]}" \
  -framework UIKit -framework Foundation -framework AVFoundation -framework GameController \
  -framework QuartzCore -framework CoreGraphics -framework UniformTypeIdentifiers -dead_strip

# Info.plist + 아이콘
cp "$HERE/res/Info.plist" "$APP/Info.plist"
PB=/usr/libexec/PlistBuddy
[ "$KIND" = device ] || $PB -c "Delete :UIRequiredDeviceCapabilities" "$APP/Info.plist" || true
if [ "$KIND" = device ]; then PLAT=iphoneos; else PLAT=iphonesimulator; fi
$PB -c "Add :CFBundleSupportedPlatforms array" "$APP/Info.plist"
$PB -c "Add :CFBundleSupportedPlatforms:0 string $( [ $KIND = device ] && echo iPhoneOS || echo iPhoneSimulator )" "$APP/Info.plist"
$PB -c "Add :DTPlatformName string $PLAT" "$APP/Info.plist"
$PB -c "Add :DTSDKName string $PLAT$(xcrun --sdk $SDK --show-sdk-version)" "$APP/Info.plist"
$PB -c "Add :DTPlatformVersion string $(xcrun --sdk $SDK --show-sdk-version)" "$APP/Info.plist"
$PB -c "Add :DTXcode string $(xcodebuild -version | awk 'NR==1{gsub(/\./,"");print $2}')" "$APP/Info.plist" || true
xcrun actool "$HERE/res/Assets.xcassets" --compile "$APP" --platform $PLAT \
  --minimum-deployment-target $MINOS --app-icon AppIcon --target-device iphone --target-device ipad \
  --output-partial-info-plist "$OUT/icon.plist" --output-format human-readable-text > "$OUT/actool.log"
$PB -c "Merge $OUT/icon.plist" "$APP/Info.plist"
plutil -convert binary1 "$APP/Info.plist"
printf 'APPL????' > "$APP/PkgInfo"

if [ "$KIND" = device ]; then
  # 서명하지 않은 IPA
  rm -rf "$OUT/Payload"; mkdir -p "$OUT/Payload"
  cp -R "$APP" "$OUT/Payload/"
  (cd "$OUT" && rm -f M480GBA.ipa && zip -qry M480GBA.ipa Payload)
  cp "$OUT/M480GBA.ipa" "$HERE/build/M480GBA.ipa"
  echo "IPA: $HERE/build/M480GBA.ipa ($(du -h "$HERE/build/M480GBA.ipa" | cut -f1))"
else
  codesign --force --sign - "$APP"
  echo "APP: $APP"
fi
