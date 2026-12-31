// File: ./src/kernel/arch/x86_64/switch.S
// ==============================================================================
// jOS x86_64 Context Switch & Task Stack Init (System V AMD64 ABI)
// ==============================================================================

.section .text

// void arch_context_switch(UINT64* old_sp [%rdi], UINT64 new_sp [%rsi])
.global arch_context_switch
arch_context_switch:
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    movq %rsp, (%rdi)
    movq %rsi, %rsp

    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    ret

// UINT64 arch_task_stack_init(UINT64 stack_top [%rdi], void (*trampoline)(void) [%rsi])
.global arch_task_stack_init
arch_task_stack_init:
    andq $-16, %rdi
    subq $56, %rdi
    leaq arch_task_entry_trampoline(%rip), %rax
    movq %rax, 48(%rdi)   // ret target (leaves RSP % 16 == 0)
    movq $0,   40(%rdi)   // rbp
    movq $0,   32(%rdi)   // rbx
    movq %rsi, 24(%rdi)   // r12 = C trampoline pointer
    movq $0,   16(%rdi)   // r13
    movq $0,    8(%rdi)   // r14
    movq $0,    0(%rdi)   // r15
    movq %rdi, %rax
    ret

arch_task_entry_trampoline:
    xorq %rbp, %rbp
    callq *%r12           // Pushes 8B return addr -> RSP % 16 == 8 at C entry
1:
    cli
    hlt
    jmp 1b

// void arch_fpu_save(ArchFpuState* state [%rdi]) — 16-byte aligned, 512 B
.global arch_fpu_save
arch_fpu_save:
    fxsave64 (%rdi)
    ret

// void arch_fpu_restore(const ArchFpuState* state [%rdi]) — 16-byte aligned, 512 B
.global arch_fpu_restore
arch_fpu_restore:
    fxrstor64 (%rdi)
    ret

.section .note.GNU-stack,"",@progbits