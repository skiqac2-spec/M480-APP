#!/bin/bash
# Runs the APK in an Android emulator with the 64MB / 32MB test ROMs and takes screenshots.
#   test/emulator_test.sh APK ROMDIR OUTDIR
# The 64MB ROM is opened through a URI (ContentResolver -> file descriptor, the same
# native path the SAF file picker uses); the 32MB ROM through a plain path.
APK=$1; ROMS=$2; OUT=$3
PKG=com.m480.emu
mkdir -p "$OUT"
shot() { adb exec-out screencap -p > "$OUT/$1.png"; echo "screenshot $1"; }
adb wait-for-device
adb root >/dev/null 2>&1; sleep 3; adb wait-for-device
adb shell settings put system accelerometer_rotation 0
adb shell settings put system user_rotation 0
adb install -r -g "$APK" || exit 1
adb logcat -c
adb shell am start -W -n $PKG/.MainActivity
sleep 4
shot android-1-start

# Put the ROMs in the app's private folder, owned by the app and with its SELinux label
# (files pushed into shared storage by adb are unreadable for the app: storage_file label).
adb push "$ROMS/test64.gba" /data/local/tmp/test64.gba
adb push "$ROMS/test32.gba" /data/local/tmp/test32.gba
D=/data/data/$PKG/files/roms
adb shell "mkdir -p $D && cp /data/local/tmp/test64.gba /data/local/tmp/test32.gba $D/ \
  && U=\$(stat -c %u /data/data/$PKG) && chown -R \$U:\$U /data/data/$PKG/files \
  && CTX=\$(ls -Zd /data/data/$PKG | awk '{print \$1}') && chcon -R \$CTX /data/data/$PKG/files \
  && chmod 700 $D && chmod 600 $D/*.gba && ls -lZ $D" || { echo "ROM COPY FAILED"; exit 1; }

adb shell am start -n $PKG/.MainActivity -a android.intent.action.VIEW -d "file://$D/test64.gba"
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
adb shell am start -n $PKG/.MainActivity --es rom_path $D/test32.gba
sleep 12
shot android-5-test32-portrait
adb logcat -d > "$OUT/logcat.txt"
grep -E "M480Emu|FATAL|AndroidRuntime|avc: denied.*m480" "$OUT/logcat.txt" | grep -v "VM exiting" | tail -40
ls -la $OUT
if grep -q "FATAL EXCEPTION" "$OUT/logcat.txt"; then echo "APP CRASHED"; exit 1; fi
adb shell pidof $PKG || { echo "APP NOT RUNNING"; exit 1; }
echo "EMULATOR RUN OK"
