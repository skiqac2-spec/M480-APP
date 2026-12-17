@ M480 매퍼 시험 롬 시작 코드
    .section .text.start, "ax"
    .arm
    .global _start
_start:
    b       rom_start
    .fill   156, 1, 0           @ 로고 자리 (내장 바이오스는 검사하지 않음)
    .ascii  "M480MAPTEST "      @ 0xA0 제목 12자
    .ascii  "M48T"              @ 0xAC 게임 코드
    .ascii  "01"                @ 0xB0 제작사
    .byte   0x96                @ 0xB2 고정값
    .byte   0, 0                @ 0xB3 기종, 0xB4 장치
    .fill   7, 1, 0             @ 0xB5 예약
    .byte   0                   @ 0xBC 버전
    .byte   0                   @ 0xBD 헤더 체크섬 (make_rom.py 가 채움)
    .fill   2, 1, 0             @ 0xBE 예약
rom_start:
    mov     r0, #0x12           @ IRQ 모드 스택
    msr     cpsr_c, r0
    ldr     sp, =0x03007FA0
    mov     r0, #0x1F           @ 시스템 모드 스택
    msr     cpsr_c, r0
    ldr     sp, =0x03007F00
    ldr     r0, =main
    bx      r0
    .ltorg
    .section .rodata
    .ascii  "SRAM_V113"         @ 세이브 종류 표시 (SRAM)
    .align 2
