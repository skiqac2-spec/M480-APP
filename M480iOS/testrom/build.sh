#!/bin/bash
# Compiles the mapper test program (needs arm-none-eabi-gcc) -> main.bin
# then: python3 make_rom.py main.bin m480_maptest_48mb.gba 48
set -e
cd "$(dirname "$0")"
CF="-mcpu=arm7tdmi -mthumb -mthumb-interwork -O2 -ffreestanding -fno-builtin -nostdlib -Wall"
arm-none-eabi-gcc -mcpu=arm7tdmi -c crt0.S -o crt0.o
arm-none-eabi-gcc $CF -c main.c -o main.o
arm-none-eabi-gcc $CF -T gba.ld crt0.o main.o -lgcc -o main.elf
arm-none-eabi-objcopy -O binary main.elf main.bin
rm -f crt0.o main.o
ls -l main.bin
