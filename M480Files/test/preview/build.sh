#!/bin/sh
# PC 미리보기판 빌드 (mingw-w64)
cd "$(dirname "$0")/../.."
L=third_party/lzma
x86_64-w64-mingw32-gcc -O1 -DUNICODE -D_UNICODE -DPREVIEW_W=320 -DPREVIEW_H=294 -DPREVIEW_FONT=L\"NanumGothic\" \
  -DZ7_PPMD_SUPPORT -DMINIZ_NO_STDIO -DMINIZ_NO_TIME \
  -o /tmp/M480Files-preview.exe src/main.c src/arc.c third_party/miniz.c \
  $L/7zAlloc.c $L/7zArcIn.c $L/7zBuf.c $L/7zCrc.c $L/7zCrcOpt.c $L/7zDec.c $L/7zStream.c $L/Bcj2.c $L/Bra.c $L/Bra86.c \
  $L/BraIA64.c $L/CpuArch.c $L/Delta.c $L/Lzma2Dec.c $L/LzmaDec.c $L/Ppmd7.c $L/Ppmd7Dec.c \
  -mwindows -municode -lgdi32 -lshell32
