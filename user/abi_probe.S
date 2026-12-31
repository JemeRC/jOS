.section .rodata
message: .ascii "Linux ABI probe passed\n"
#define length 23
.if (. - message) != length
.error "update probe length"
.endif
path: .asciz "/bin/sh"
.section .note.GNU-stack,"",%progbits
// Freestanding Linux LP64 executable. No jOS headers, crt0 or libc.
// Check ENOSYS, EBADF and O_CLOEXEC via openat and fcntl(F_GETFD).
#define LINUX_CLOEXEC 0x80000
.text
.global _start
_start:
#if defined(__x86_64__)
    mov $9999, %eax
    syscall
    cmp $-38, %rax
    jne 1f
    mov $3, %eax
    mov $-1, %edi
    syscall
    cmp $-9, %rax
    jne 1f
    mov $257, %eax
    mov $-100, %edi
    lea path(%rip), %rsi
    mov $LINUX_CLOEXEC, %edx
    syscall
    test %rax, %rax
    js 1f
    mov %eax, %edi
    mov $72, %eax
    mov $1, %esi
    syscall
    cmp $1, %rax
    jne 1f
    mov $3, %eax
    syscall
    test %rax, %rax
    jne 1f
    mov $1, %eax
    mov $1, %edi
    lea message(%rip), %rsi
    mov $length, %edx
    syscall
    cmp $length, %rax
    jne 1f
    xor %edi, %edi
    jmp 2f
1:  mov $1, %edi
2:  mov $60, %eax
    syscall
    ud2
#elif defined(__aarch64__)
    mov x8, #9999
    svc #0
    cmn x0, #38
    b.ne 1f
    mov x8, #57
    mov x0, #-1
    svc #0
    cmn x0, #9
    b.ne 1f
    mov x8, #56
    mov x0, #-100
    adr x1, path
    mov x2, #LINUX_CLOEXEC
    svc #0
    cmp x0, #0
    b.lt 1f
    mov x19, x0
    mov x8, #25
    mov x1, #1
    svc #0
    cmp x0, #1
    b.ne 1f
    mov x0, x19
    mov x8, #57
    svc #0
    cbnz x0, 1f
    mov x8, #64
    mov x0, #1
    adr x1, message
    mov x2, #length
    svc #0
    mov x3, #length
    cmp x0, x3
    b.ne 1f
    mov x0, #0
    b 2f
1:  mov x0, #1
2:  mov x8, #93
    svc #0
    brk #0
#elif defined(__riscv)
    li a7, 9999
    ecall
    li t0, -38
    bne a0, t0, 1f
    li a7, 57
    li a0, -1
    ecall
    li t0, -9
    bne a0, t0, 1f
    li a7, 56
    li a0, -100
    lla a1, path
    li a2, LINUX_CLOEXEC
    ecall
    bltz a0, 1f
    mv s0, a0
    li a7, 25
    li a1, 1
    ecall
    li t0, 1
    bne a0, t0, 1f
    mv a0, s0
    li a7, 57
    ecall
    bnez a0, 1f
    li a7, 64
    li a0, 1
    lla a1, message
    li a2, length
    ecall
    li t0, length
    bne a0, t0, 1f
    li a0, 0
    j 2f
1:  li a0, 1
2:  li a7, 93
    ecall
    ebreak
#else
#error Unsupported target
#endif
