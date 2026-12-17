#!/bin/bash
# 시험 롬 빌드 (arm-none-eabi-gcc 필요). 결과: m480test.gba (48MB), normal32.gba (32MB 일반 롬: 뱅크 쓰기가 무시되어야 함)
set -e
cd "$(dirname "$0")"
arm-none-eabi-gcc -mcpu=arm7tdmi -marm -O2 -nostdlib -ffreestanding -fno-builtin -T link.ld crt0.s main.c -o test.elf
arm-none-eabi-objcopy -O binary test.elf test.bin
python3 make_rom.py test.bin m480test.gba 48
python3 make_rom.py test.bin normal32.gba 32
ls -la *.gba
