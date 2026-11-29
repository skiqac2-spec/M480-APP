/* KTF WIPI-C native bridge (ARM, GNU as).
 * The game's client.bin runs directly on the CPU. Every platform function
 * it can call is a tiny generated stub:
 *     ldr r12, [pc]      @ function id
 *     ldr pc,  [pc]      @ -> ktf_dispatch_entry
 *     .word id
 *     .word ktf_dispatch_entry
 * ktf_dispatch_entry turns r0-r3 + stack arguments into one array and calls
 *     u64 ktf_dispatch(u32 id, u32 *args)
 * whose 64-bit result comes back in r0:r1.
 */
    .syntax unified
    .text
    .arm
    .align 2

    .global ktf_dispatch_entry
ktf_dispatch_entry:
    push    {r0-r3}             @ args[0..3]; caller stack args follow at sp+16
    push    {r4, lr}            @ keep 8-byte alignment
    ldr     r4, =ktf_last_lr
    str     lr, [r4]
    mov     r0, r12
    add     r1, sp, #8
    bl      ktf_dispatch
    pop     {r4, lr}
    add     sp, sp, #16
    bx      lr
    .ltorg

/* java_jump_N(arg1..argN, address): call address(arg1, arg2, arg3)
 * keeping any stack arguments in place (tail call). Thumb so that the
 * game's Thumb "mov pc, rX" calls land correctly. */
    .thumb
    .align 2
    .global ktf_java_jump_1
#ifdef __ELF__
    .type ktf_java_jump_1, %function
#endif
    .thumb_func
ktf_java_jump_1:
    mov     r12, r1
    movs    r1, #0
    movs    r2, #0
    bx      r12

    .global ktf_java_jump_2
#ifdef __ELF__
    .type ktf_java_jump_2, %function
#endif
    .thumb_func
ktf_java_jump_2:
    mov     r12, r2
    movs    r2, #0
    bx      r12

    .global ktf_java_jump_3
#ifdef __ELF__
    .type ktf_java_jump_3, %function
#endif
    .thumb_func
ktf_java_jump_3:
    mov     r12, r3
    bx      r12

    .arm
    .align 2
/* u64 ktf_call(void *fn, const u32 *args, int n): call a guest function
 * (ARM or Thumb, bit 0) with n word arguments. */
    .global ktf_call
ktf_call:
    push    {r4-r7, lr}
    sub     sp, sp, #4          @ 8-byte alignment (5 regs pushed)
    mov     r4, r0              @ fn
    mov     r5, r1              @ args
    mov     r6, r2              @ n
    mov     r7, sp
    subs    r3, r6, #4          @ stack args count
    movle   r3, #0
    add     r3, r3, #1
    bic     r3, r3, #1          @ keep even -> 8-byte aligned
    sub     sp, sp, r3, lsl #2
    mov     r2, #4
1:  cmp     r2, r6
    bge     2f
    ldr     r12, [r5, r2, lsl #2]
    sub     r1, r2, #4
    str     r12, [sp, r1, lsl #2]
    add     r2, r2, #1
    b       1b
2:  cmp     r6, #0
    ldrgt   r0, [r5]
    cmp     r6, #1
    ldrgt   r1, [r5, #4]
    cmp     r6, #2
    ldrgt   r2, [r5, #8]
    cmp     r6, #3
    ldrgt   r3, [r5, #12]
    mov     lr, pc
    bx      r4
    mov     sp, r7
    add     sp, sp, #4
    pop     {r4-r7, lr}
    bx      lr

/* jump into a guest exception restore routine: restore(ctx, target).
 * Never returns (the routine reloads sp/pc from the saved context). */
    .global ktf_unwind
ktf_unwind:
    mov     r12, r2
    bx      r12
