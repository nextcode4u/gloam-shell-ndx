/* SPDX-License-Identifier: GPL-3.0-or-later
 * Show palette black while the SDK clears BSS. Keep the standard ARM9
 * entry signature and branch to the unmodified CRT without using a stack. */
.syntax unified
.section .text.gloam_start,"ax",%progbits
.arm
.global gloam_start
.type gloam_start, %function
gloam_start:
    mov r0, #0x04000000
    str r0, [r0, #0x208]
    mov r0, #0x13
    msr cpsr_fc, r0
    mov r0, #0x04000000
    ldr r1, =0x820f
    add r2, r0, #0x300
    strh r1, [r2, #4]
    mov r2, #0x05000000
    mov r1, #0
    strh r1, [r2]
    add r2, r2, #1024
    strh r1, [r2]
    mov r1, #0x10000
    str r1, [r0]
    add r0, r0, #4096
    str r1, [r0]
    b _start
.size gloam_start, .-gloam_start
