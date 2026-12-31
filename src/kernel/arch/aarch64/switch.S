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

.arch_extension fp

// void arch_fpu_reset(void) — caller must already have CPACR_EL1.FPEN = 0b11
.balign 16
.global arch_fpu_reset
arch_fpu_reset:
    msr fpcr, xzr
    msr fpsr, xzr
    ret

// void arch_fpu_save(ArchFpuState* state [x0]) — 16-byte aligned, 528 B
.balign 16
.global arch_fpu_save
arch_fpu_save:
    stp q0,  q1,  [x0, #0]
    stp q2,  q3,  [x0, #32]
    stp q4,  q5,  [x0, #64]
    stp q6,  q7,  [x0, #96]
    stp q8,  q9,  [x0, #128]
    stp q10, q11, [x0, #160]
    stp q12, q13, [x0, #192]
    stp q14, q15, [x0, #224]
    stp q16, q17, [x0, #256]
    stp q18, q19, [x0, #288]
    stp q20, q21, [x0, #320]
    stp q22, q23, [x0, #352]
    stp q24, q25, [x0, #384]
    stp q26, q27, [x0, #416]
    stp q28, q29, [x0, #448]
    stp q30, q31, [x0, #480]
    mrs x1, fpcr
    mrs x2, fpsr
    str x1, [x0, #512]
    str x2, [x0, #520]
    ret

// void arch_fpu_restore(const ArchFpuState* state [x0]) — 16-byte aligned, 528 B
.balign 16
.global arch_fpu_restore
arch_fpu_restore:
    ldp q0,  q1,  [x0, #0]
    ldp q2,  q3,  [x0, #32]
    ldp q4,  q5,  [x0, #64]
    ldp q6,  q7,  [x0, #96]
    ldp q8,  q9,  [x0, #128]
    ldp q10, q11, [x0, #160]
    ldp q12, q13, [x0, #192]
    ldp q14, q15, [x0, #224]
    ldp q16, q17, [x0, #256]
    ldp q18, q19, [x0, #288]
    ldp q20, q21, [x0, #320]
    ldp q22, q23, [x0, #352]
    ldp q24, q25, [x0, #384]
    ldp q26, q27, [x0, #416]
    ldp q28, q29, [x0, #448]
    ldp q30, q31, [x0, #480]
    ldr x1, [x0, #512]
    ldr x2, [x0, #520]
    msr fpcr, x1
    msr fpsr, x2
    ret

.arch_extension nofp