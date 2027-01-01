    .section .crt,"ax"
    .arm
    .global _start
_start: b start
    .space 156
    .ascii "ZEMU TEST   ZTST00"
    .byte 0x96, 0, 0
    .space 7
    .byte 0, 0, 0, 0
start:
    ldr sp, =0x03007F00
    ldr r0, =_start
    ldr r1, =main
    bx r1
