@ Minimal GBA start-up for the M480 mapper test ROM (no libgba needed).
    .section .crt0, "ax"
    .arm
    .global _start
_start:
    b       reset
    .fill   188, 1, 0          @ header (logo/title/checksum) is filled in by make_rom.py

reset:
    mov     r0, #0x12          @ IRQ mode
    msr     cpsr_c, r0
    ldr     sp, =0x03007FA0
    mov     r0, #0x1F          @ System mode
    msr     cpsr_c, r0
    ldr     sp, =0x03007F00

    @ copy .data to IWRAM, clear .bss
    ldr     r0, =__data_lma
    ldr     r1, =__data_start
    ldr     r2, =__data_end
1:  cmp     r1, r2
    ldrlo   r3, [r0], #4
    strlo   r3, [r1], #4
    blo     1b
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
    .ltorg
