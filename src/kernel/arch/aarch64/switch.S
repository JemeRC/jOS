// File: ./src/kernel/arch/aarch64/switch.S
// ==============================================================================
// jOS AArch64 Context Switch & Task Stack Init (AAPCS64)
// ==============================================================================

.section .text

// void arch_context_switch(UINT64* old_sp [x0], UINT64 new_sp [x1])
.balign 16
.global arch_context_switch
arch_context_switch:
    sub sp, sp, #96
    stp x19, x20, [sp, #0]
    stp x21, x22, [sp, #16]
    stp x23, x24, [sp, #32]
    stp x25, x26, [sp, #48]
    stp x27, x28, [sp, #64]
    stp x29, x30, [sp, #80]

    mov x2, sp
    str x2, [x0]
    mov sp, x1

    ldp x19, x20, [sp, #0]
    ldp x21, x22, [sp, #16]
    ldp x23, x24, [sp, #32]
    ldp x25, x26, [sp, #48]
    ldp x27, x28, [sp, #64]
    ldp x29, x30, [sp, #80]
    add sp, sp, #96
    ret

// UINT64 arch_task_stack_init(UINT64 stack_top [x0], void (*trampoline)(void) [x1])
.balign 16
.global arch_task_stack_init
arch_task_stack_init:
    bic x0, x0, #0xF
    sub x0, x0, #96
    stp xzr, xzr, [x0, #0]    // x19, x20
    stp xzr, xzr, [x0, #16]   // x21, x22
    stp xzr, xzr, [x0, #32]   // x23, x24
    stp xzr, xzr, [x0, #48]   // x25, x26
    stp xzr, xzr, [x0, #64]   // x27, x28
    stp xzr, x1,  [x0, #80]   // x29 (FP) = 0, x30 (LR) = trampoline
    ret