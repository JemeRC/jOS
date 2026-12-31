// File: ./jLibC/src/setjmp/setjmp_aarch64.S
// ==============================================================================
// jLibC setjmp()/longjmp() — AArch64 AAPCS64 ABI
// Layout: [0..79] x19-x28, [80..95] x29/x30, [96] sp, [104] pad,
//         [112..175] d8-d15 (when __ARM_FP is defined)
// ==============================================================================

#ifndef JLIBC_SETJMP_SYM
#define JLIBC_SETJMP_SYM  setjmp
#endif
#ifndef JLIBC_LONGJMP_SYM
#define JLIBC_LONGJMP_SYM longjmp
#endif

.text

.p2align 2
.global JLIBC_SETJMP_SYM
.type JLIBC_SETJMP_SYM, %function
JLIBC_SETJMP_SYM:
    stp x19, x20, [x0, #0]
    stp x21, x22, [x0, #16]
    stp x23, x24, [x0, #32]
    stp x25, x26, [x0, #48]
    stp x27, x28, [x0, #64]
    stp x29, x30, [x0, #80]
    mov x2, sp
    str x2,       [x0, #96]
#if defined(__ARM_FP)
    stp d8,  d9,  [x0, #112]
    stp d10, d11, [x0, #128]
    stp d12, d13, [x0, #144]
    stp d14, d15, [x0, #160]
#endif
    mov w0, #0
    ret
.size JLIBC_SETJMP_SYM, .-JLIBC_SETJMP_SYM

.p2align 2
.global JLIBC_LONGJMP_SYM
.type JLIBC_LONGJMP_SYM, %function
JLIBC_LONGJMP_SYM:
    ldp x19, x20, [x0, #0]
    ldp x21, x22, [x0, #16]
    ldp x23, x24, [x0, #32]
    ldp x25, x26, [x0, #48]
    ldp x27, x28, [x0, #64]
    ldp x29, x30, [x0, #80]
    ldr x2,       [x0, #96]
    mov sp, x2
#if defined(__ARM_FP)
    ldp d8,  d9,  [x0, #112]
    ldp d10, d11, [x0, #128]
    ldp d12, d13, [x0, #144]
    ldp d14, d15, [x0, #160]
#endif
    cmp  w1, #0
    cinc w0, w1, eq          // Return 1 if val == 0, else val.
    ret
.size JLIBC_LONGJMP_SYM, .-JLIBC_LONGJMP_SYM

.section .note.GNU-stack,"",%progbits