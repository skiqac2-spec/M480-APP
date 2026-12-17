#!/bin/bash
# iOS 시뮬레이터에서 앱을 띄워 화면을 찍고 속도 기록을 남긴다 (GitHub Actions macOS 러너용)
set -uo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
OUT=$HERE/build/shots
mkdir -p "$OUT"
BID=com.skiqac2.m480gba

UDID=$(xcrun simctl list devices available -j | python3 -c '
import json, sys, re
d = json.load(sys.stdin)["devices"]
best = None
for rt, lst in d.items():
    m = re.search(r"iOS-(\d+)-(\d+)", rt)
    if not m: continue
    ver = (int(m.group(1)), int(m.group(2)))
    for x in lst:
        n = x["name"]
        if re.fullmatch(r"iPhone \d+( Pro)?", n):
            key = (ver, "Pro" not in n, n)
            if best is None or key > best[0]: best = (key, x["udid"], n, rt)
print(best[1]); print(best[2] + " / " + best[3], file=sys.stderr)
')
echo "simulator: $UDID"
xcrun simctl boot "$UDID" 2>/dev/null || true
xcrun simctl bootstatus "$UDID" -b
xcrun simctl status_bar "$UDID" override --time 9:41 --batteryState charged --batteryLevel 100 --wifiBars 3 --cellularBars 4 || true
xcrun simctl install "$UDID" "$HERE/build/sim/M480GBA.app"

DATA=$(xcrun simctl get_app_container "$UDID" $BID data)
mkdir -p "$DATA/Documents/TestROMs"
ROM="$DATA/Documents/TestROMs/M480_XROM_Test_48MB.gba"
cp "$HERE/build/xrom48.gba" "$ROM"

run() {   # run <이름> <초> <인자...>
  local name=$1 secs=$2; shift 2
  xcrun simctl terminate "$UDID" $BID 2>/dev/null || true
  sleep 1
  xcrun simctl launch --stderr="$OUT/$name.log" --stdout="$OUT/$name.out" "$UDID" $BID "$@"
  sleep "$secs"
  xcrun simctl io "$UDID" screenshot "$OUT/$name.png"
}

# 첫 실행은 (특히 인텔 러너에서) 느리므로 한 번 띄워 두고 기다린다
run warmup 25 -addrom "$ROM"
# 1) 롬 목록 (bookmark 로 롬을 기억하는 흐름 시험)
run library 10 -addrom "$ROM"
# 2) 세로 화면 게임 (목록의 첫 롬을 bookmark 로 열기)
run game_portrait 45 -addrom "$ROM" -autoplay 0 -showfps
# 3) 가로 화면
run game_landscape 30 -addrom "$ROM" -autoplay 0 -showfps -landscape
# 4) 최고 속도 측정 (처음 1200 프레임을 쉬지 않고 돌림) + 이후 실시간 fps
run benchmark 45 -addrom "$ROM" -autoplay 0 -benchmark -showfps
xcrun simctl terminate "$UDID" $BID 2>/dev/null || true

echo "== 기록"
for f in "$OUT"/*.log; do echo "-- $f"; grep -h "M480\]" "$f" | grep -v "fps=" ; grep -h "fps=" "$f" | tail -3; done || true
ls -la "$OUT"
# 시뮬레이터가 저장한 SRAM (시험 롬이 결과를 SRAM 에 적는다)
ls -la "$DATA/Documents/Saves" || true
python3 - "$DATA/Documents/Saves/M480_XROM_Test_48MB.sav" <<'EOF' || true
import sys
d = open(sys.argv[1], 'rb').read()
print("SRAM magic:", d[0:4], "tests:", d[7], "pass:", d[5], "fail:", d[6], "banks:", list(d[0x60:0x64]))
EOF
