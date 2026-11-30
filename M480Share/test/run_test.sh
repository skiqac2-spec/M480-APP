#!/bin/bash
# 통신 시험: PC 쪽(t_pc)과 M480 쪽(t_m480)을 같은 컴퓨터에서 띄워 실제로 주고받음
D=$(cd "$(dirname "$0")" && pwd)
ME=$(hostname -I | cut -d" " -f1)
rm -rf /tmp/sr /tmp/stop_*; mkdir -p "/tmp/sr/Storage Card/M480Cap" "/tmp/sr/Program Files/M480Share" /tmp/sr/pc /tmp/sr/pcfiles
head -c 50000 /dev/urandom > "/tmp/sr/Storage Card/M480Cap/old_shot.png"
head -c 3000000 /dev/urandom > "/tmp/sr/pcfiles/게임 파일.cab"
export SHIM_ROOT=/tmp/sr SHIM_MYIP=$ME
cd /tmp; ("$D"/t_pc '\pcfiles\게임 파일.cab' > /tmp/pc.log 2>&1 &) ; sleep 1
("$D"/t_m480 $1 > /tmp/m.log 2>&1 &); sleep 5
head -c 120000 /dev/urandom > "/tmp/sr/Storage Card/M480Cap/shot_새캡처.png"
touch "/tmp/sr/Storage Card/M480Cap/rec_1.avi.lock"; head -c 2000000 /dev/urandom > "/tmp/sr/Storage Card/M480Cap/rec_1.avi"
sleep 6; rm "/tmp/sr/Storage Card/M480Cap/rec_1.avi.lock"; sleep 6
touch /tmp/stop_pc /tmp/stop_m480; sleep 2
grep -v "conn=" /tmp/m.log | head -30; grep "conn=" /tmp/m.log | tail -2; tail -3 /tmp/pc.log; find /tmp/sr -type f | sort
cd /tmp/sr && md5sum "pcfiles/게임 파일.cab" "Storage Card/M480Share/게임 파일.cab" "Storage Card/M480Cap/rec_1.avi" "pc/M480 받은 파일/rec_1.avi" "Storage Card/M480Cap/shot_새캡처.png" "pc/M480 받은 파일/shot_새캡처.png"
