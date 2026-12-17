@ M480 확장 롬 매퍼 시험용 롬 - 시작 코드와 카트리지 헤더
@ (로고 영역은 0으로 둔다: gpSP 내장 BIOS는 로고를 검사하지 않는다)
    .section .text.start, "ax"
    .arm
    .global _start
_start:
    b       rom_start
    .fill   156, 1, 0               @ 0x04-0x9F logo (blank)
    .ascii  "M480XROMTEST"          @ 0xA0 title
    .ascii  "M48E"                  @ 0xAC game code
    .ascii  "00"                    @ 0xB0 maker
    .byte   0x96                    @ 0xB2 fixed
    .byte   0, 0                    @ 0xB3 unit, 0xB4 device
    .fill   7, 1, 0                 @ 0xB5-0xBB
    .byte   0                       @ 0xBC version
    .byte   0                       @ 0xBD header checksum (mkrom.py)
    .byte   0, 0                    @ 0xBE-0xBF
rom_start:                          @ 0xC0
    b       real_start
    .fill   28, 1, 0                @ 0xC4-0xDF (GPIO port area, keep clear)
    .global rom_info
rom_info:                           @ 0xE0
    .ascii  "M480"                  @ magic
    .word   0                       @ 0xE4 file size in bytes (mkrom.py)
    .ascii  "SRAM_V113"             @ save type string for emulators
    .align  2
real_start:
    mov     r0, #0x12               @ IRQ mode
    msr     cpsr_c, r0
    ldr     sp, =0x03007FA0
    mov     r0, #0x1F               @ system mode
    msr     cpsr_c, r0
    ldr     sp, =0x03007F00
    @ copy .data
    ldr     r0, =__data_lma
    ldr     r1, =__data_start
    ldr     r2, =__data_end
1:  cmp     r1, r2
    ldrlo   r3, [r0], #4
    strlo   r3, [r1], #4
    blo     1b
    @ clear .bss
    ldr     r1, =__bss_start
    ldr     r2, =__bss_end
    mov     r3, #0
2:  cmp     r1, r2
    strlo   r3, [r1], #4
    blo     2b
    ldr     r0, =main
    mov     lr, pc
    bx      r0
3:  b       3b
    .pool
