# 시험 롬 빌드 (arm-none-eabi-gcc 필요). 결과 testrom.bin 은 저장소에 함께 올려 둔다.
CC      = arm-none-eabi-gcc
OBJCOPY = arm-none-eabi-objcopy
CFLAGS  = -mcpu=arm7tdmi -mthumb -mthumb-interwork -O2 -ffreestanding -fno-builtin -nostdlib

testrom.bin: testrom.elf
	$(OBJCOPY) -O binary $< $@

testrom.elf: crt0.s main.c link.ld
	$(CC) $(CFLAGS) -T link.ld crt0.s main.c -lgcc -o $@

roms: testrom.bin
	python3 mkrom.py testrom.bin xrom48.gba 48
	python3 mkrom.py testrom.bin xrom32.gba 32

clean:
	rm -f testrom.elf testrom.bin *.gba
