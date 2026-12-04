#!/bin/sh
# desktop screenshots under Wine: env -i is required (Wine aborts with the sandbox environment).
# needs build/M480Tube-win32.exe (make win), /tmp/search.json (search response body) and Xvfb.
# usage: shot.sh "<script>" [extra env...]
cd /home/claude/m480-app/M480Tube/build
exec env -i HOME=/root PATH=/usr/bin:/bin WINEPREFIX=/tmp/wp WINEDEBUG=-all M480TUBE_W=320 M480TUBE_H=294 \
  M480TUBE_LISTMOCK=/tmp/search.json M480TUBE_FONT="Noto Sans CJK KR" M480TUBE_SCRIPT="$1" $2 $3 timeout 90 xvfb-run -a /usr/lib/wine/wine M480Tube-win32.exe
