/* SPDX-License-Identifier: GPL-3.0-or-later
 * Gloam's DSWifi lock ABI for both CPUs. The SDK uses a zero-initialized
 * uncached u32. Only these entry points assign it. Byte 0 is a test-and-set
 * gate, byte 1 identifies the owner (ARM7 = 1, ARM9 = 2).
 *
 * A losing SWP of the whole word can temporarily replace the owner's ID
 * just as it tries to release. SWPB always exchanges the same busy value
 * and never touches the ID. There is no restore or timed-out acquisition.
 */
.syntax unified
.arm
.section .text.SLasm_Acquire,"ax",%progbits
.balign 4
.global SLasm_Acquire
.type SLasm_Acquire, %function
SLasm_Acquire:
    ldrb    r2, [r0]
    cmp     r2, #0
    bne     1f
    mov     r2, #1
    swpb    r3, r2, [r0]
    cmp     r3, #0
    strbeq  r1, [r0, #1]
1:
    moveq   r0, #0
    movne   r0, #1
    bx      lr
.size SLasm_Acquire, .-SLasm_Acquire

.section .text.SLasm_Release,"ax",%progbits
.balign 4
.global SLasm_Release
.type SLasm_Release, %function
SLasm_Release:
    ldrb    r2, [r0, #1]
    cmp     r2, r1
    movne   r0, #2
    bxne    lr
    mov     r2, #0
    strb    r2, [r0, #1]
    swpb    r3, r2, [r0]
    mov     r0, #0
    bx      lr
.size SLasm_Release, .-SLasm_Release
