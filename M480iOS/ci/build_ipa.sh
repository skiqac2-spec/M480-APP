#!/bin/bash
# macOS runner: core test -> Xcode project -> unsigned IPA -> simulator screenshots.
# Output goes to M480iOS/build/out
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=$ROOT/build/out
mkdir -p "$OUT"
cd "$ROOT"

echo "== gpSP core + M480 mapper patch"
core/fetch_core.sh

echo "== core-only mapper test (interpreter, arm64 macOS)"
OUT=$ROOT/build/coretest tests/run_coretest.sh 2>&1 | tee "$OUT/coretest.log"
grep -q "RESULT: ALL PASSED" "$OUT/coretest.log"
cp build/coretest/m480_maptest_48mb.gba build/

echo "== Xcode project"
command -v xcodegen >/dev/null || brew install xcodegen
xcodegen generate

echo "== device build (unsigned)"
xcodebuild -project M480GBA.xcodeproj -scheme M480GBA -configuration Release -sdk iphoneos \
  -destination 'generic/platform=iOS' -derivedDataPath build/dd \
  CODE_SIGNING_ALLOWED=NO CODE_SIGNING_REQUIRED=NO CODE_SIGN_IDENTITY="" build | tail -n 30
APP=build/dd/Build/Products/Release-iphoneos/M480GBA.app
test -d "$APP"
rm -rf build/Payload && mkdir -p build/Payload
cp -R "$APP" build/Payload/
(cd build && rm -f "$OUT/M480GBA.ipa" && zip -qry "$OUT/M480GBA.ipa" Payload)
ls -l "$OUT/M480GBA.ipa"
lipo -info "$APP/M480GBA"

echo "== simulator build + screenshots"
xcodebuild -project M480GBA.xcodeproj -scheme M480GBA -configuration Release -sdk iphonesimulator \
  -destination 'generic/platform=iOS Simulator' -derivedDataPath build/ddsim \
  CODE_SIGN_IDENTITY=- CODE_SIGNING_REQUIRED=NO build | tail -n 5
SIMAPP=build/ddsim/Build/Products/Release-iphonesimulator/M480GBA.app
UDID=$(xcrun simctl list devices available -j | python3 -c '
import json,sys
d=json.load(sys.stdin)["devices"]
c=[(rt,x) for rt,l in d.items() if "iOS" in rt for x in l if x["name"].startswith("iPhone")]
c.sort(key=lambda t:(t[0], "Pro" in t[1]["name"] and "Max" not in t[1]["name"]))
print(c[-1][1]["udid"])')
echo "simulator $UDID"
xcrun simctl boot "$UDID" || true
xcrun simctl bootstatus "$UDID" -b
xcrun simctl install "$UDID" "$SIMAPP"
BID=io.github.skiqac2spec.m480gba

shot() { sleep "$2"; xcrun simctl io "$UDID" screenshot "$OUT/$1.png"; }

# 1) first screen (no ROM yet)
xcrun simctl launch "$UDID" $BID
shot sim_1_home 6
xcrun simctl terminate "$UDID" $BID || true

DATA=$(xcrun simctl get_app_container "$UDID" $BID data)
cp build/m480_maptest_48mb.gba "$DATA/Documents/"
ROM="$DATA/Documents/m480_maptest_48mb.gba"

# 2) 48MB test ROM, portrait, A+B held by the test hook, FPS/bank line on
xcrun simctl launch "$UDID" $BID -M480AutoLoad "$ROM" -M480DebugButtons 257 -m480.showFps YES
shot sim_2_portrait 12
xcrun simctl terminate "$UDID" $BID || true

# 3) landscape (BOOT count 2 shows SRAM was auto-saved and reloaded)
xcrun simctl launch "$UDID" $BID -M480AutoLoad "$ROM" -M480Landscape YES -m480.showFps YES
shot sim_3_landscape 12
xcrun simctl terminate "$UDID" $BID || true

ls -l "$DATA/Documents" "$DATA/Documents/Saves" | tee "$OUT/sim_files.txt"
test -s "$DATA/Documents/Saves/m480_maptest_48mb.srm" && echo "SRAM autosave file present" | tee -a "$OUT/sim_files.txt"
xcrun simctl shutdown "$UDID" || true
ls -l "$OUT"
