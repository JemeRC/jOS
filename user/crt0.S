// File: ./user/crt0.S
.section .text.entry
.global _start
_start:
#if defined(__x86_64__)
    movq (%rsp), %rdi        // argc
    leaq 8(%rsp), %rsi       // argv
    andq $-16, %rsp
    call main
    movl %eax, %edi          // exit status (int)
    call exit
1:  jmp  1b
#elif defined(__aarch64__)
    ldr  x0, [sp, #0]        // argc
    add  x1, sp, #8          // argv
    bl   main
    bl   exit                // return value from main is already in w0
1:  b    1b
#elif defined(__riscv) || defined(__riscv__)
    ld   a0, 0(sp)           // argc
    addi a1, sp, 8           // argv
    call main
    call exit                // return value from main is already in a0
1:  j    1b
#endif

#if defined(__x86_64__)
.section .note.GNU-stack,"",@progbits
#endif