#!/bin/bash
# Runs the APK in an Android emulator with the 64MB / 32MB test ROMs and takes screenshots.
#   test/emulator_test.sh APK ROMDIR OUTDIR
APK=$1; ROMS=$2; OUT=$3
mkdir -p "$OUT"
shot() { adb exec-out screencap -p > "$OUT/$1.png"; echo "screenshot $1"; }
adb wait-for-device
adb root >/dev/null 2>&1; sleep 3; adb wait-for-device
adb shell settings put system accelerometer_rotation 0
adb shell settings put system user_rotation 0
adb install -r -g "$APK" || exit 1
adb logcat -c
adb shell am start -W -n com.m480.emu/.MainActivity
sleep 4
shot android-1-start
D=/storage/emulated/0/Android/data/com.m480.emu/files
adb shell mkdir -p $D
adb push "$ROMS/test64.gba" $D/test64.gba
adb push "$ROMS/test32.gba" $D/test32.gba
adb shell am start -n com.m480.emu/.MainActivity --es rom_path $D/test64.gba
sleep 15
shot android-2-test64-portrait
adb shell settings put system user_rotation 1
sleep 6
shot android-3-test64-landscape
adb shell input keyevent KEYCODE_BACK
sleep 3
shot android-4-menu
adb shell input keyevent KEYCODE_BACK
sleep 2
adb shell settings put system user_rotation 0
adb shell am start -n com.m480.emu/.MainActivity --es rom_path $D/test32.gba
sleep 12
shot android-5-test32-portrait
adb logcat -d > "$OUT/logcat.txt"
grep -E "M480Emu|FATAL|AndroidRuntime" "$OUT/logcat.txt" | tail -40
ls -la $OUT
if grep -q "FATAL EXCEPTION" "$OUT/logcat.txt"; then echo "APP CRASHED"; exit 1; fi
adb shell pidof com.m480.emu || { echo "APP NOT RUNNING"; exit 1; }
echo "EMULATOR RUN OK"
