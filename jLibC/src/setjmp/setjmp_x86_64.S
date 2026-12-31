// File: ./jLibC/src/setjmp/setjmp_x86_64.S
// ==============================================================================
// jLibC setjmp()/longjmp() — x86_64 System V AMD64 ABI
// Layout: [0] rbx, [8] rbp, [16] r12, [24] r13, [32] r14, [40] r15,
//         [48] caller rsp, [56] return rip
// ==============================================================================

#ifndef JLIBC_SETJMP_SYM
#define JLIBC_SETJMP_SYM  setjmp
#endif
#ifndef JLIBC_LONGJMP_SYM
#define JLIBC_LONGJMP_SYM longjmp
#endif

.text

.p2align 4
.global JLIBC_SETJMP_SYM
.type JLIBC_SETJMP_SYM, %function
JLIBC_SETJMP_SYM:
    movq  %rbx,  0(%rdi)
    movq  %rbp,  8(%rdi)
    movq  %r12, 16(%rdi)
    movq  %r13, 24(%rdi)
    movq  %r14, 32(%rdi)
    movq  %r15, 40(%rdi)
    leaq  8(%rsp), %rdx      // Caller RSP after return.
    movq  %rdx, 48(%rdi)
    movq  (%rsp), %rdx       // Return address pushed by call.
    movq  %rdx, 56(%rdi)
    xorl  %eax, %eax
    ret
.size JLIBC_SETJMP_SYM, .-JLIBC_SETJMP_SYM

.p2align 4
.global JLIBC_LONGJMP_SYM
.type JLIBC_LONGJMP_SYM, %function
JLIBC_LONGJMP_SYM:
    movl    $1, %eax
    testl   %esi, %esi
    cmovnzl %esi, %eax       // Return 1 if val == 0, else val.
    movq     0(%rdi), %rbx
    movq     8(%rdi), %rbp
    movq    16(%rdi), %r12
    movq    24(%rdi), %r13
    movq    32(%rdi), %r14
    movq    40(%rdi), %r15
    movq    48(%rdi), %rsp
    jmpq   *56(%rdi)
.size JLIBC_LONGJMP_SYM, .-JLIBC_LONGJMP_SYM

.section .note.GNU-stack,"",%progbits