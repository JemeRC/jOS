// Enter the freestanding runtime using its native C calling convention.
// The compiler handles the subsequent call to the Windows entry point.
.section .text.entry,"ax"
.global _start
_start:
#if defined(__x86_64__)
    mov %rsp, %rdi
    call win_start
    ud2
#elif defined(__aarch64__)
    mov x0, sp
    bl win_start
    brk #0
#else
#error No Windows calling convention for this target
#endif
.section .note.GNU-stack,"",%progbits
