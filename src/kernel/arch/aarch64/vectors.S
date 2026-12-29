// File: ./src/kernel/arch/aarch64/vectors.S
// ==============================================================================
// jOS AArch64 Exception Vector Table, Stack Pivot & EL0 Entry Trampoline
// Target:      AArch64 (EL1 Kernel)
// Description: Defines the 2 KiB-aligned EL1 vector table referenced by
//              VBAR_EL1, the common register save/restore stub (preserving
//              SP_EL0 on EL0 traps), arch_switch_stack_and_call(), and
//              arch_enter_user_mode().
// ==============================================================================

.section .text


// ==============================================================================
// 0. VECTOR SLOT MACRO
// ==============================================================================

.macro VECTOR_ENTRY id
    .balign 128
    sub sp, sp, #304
    stp x0, x1, [sp, #0]
    mov x0, #\id
    b   aa64_exception_common
.endm


// ==============================================================================
// 1. EL1 EXCEPTION VECTOR TABLE (VBAR_EL1)
// ==============================================================================

.balign 2048
.global aa64_vectors
aa64_vectors:
    // Group 0: Current EL (EL1) with SP0 (EL1t) — Sync, IRQ, FIQ, SError
    VECTOR_ENTRY 0
    VECTOR_ENTRY 1
    VECTOR_ENTRY 2
    VECTOR_ENTRY 3

    // Group 1: Current EL (EL1) with SPx (EL1h) — standard kernel stack mode
    VECTOR_ENTRY 4
    VECTOR_ENTRY 5
    VECTOR_ENTRY 6
    VECTOR_ENTRY 7

    // Group 2: Lower EL (EL0) executing AArch64
    VECTOR_ENTRY 8
    VECTOR_ENTRY 9
    VECTOR_ENTRY 10
    VECTOR_ENTRY 11

    // Group 3: Lower EL (EL0) executing AArch32
    VECTOR_ENTRY 12
    VECTOR_ENTRY 13
    VECTOR_ENTRY 14
    VECTOR_ENTRY 15


// ==============================================================================
// 2. COMMON EXCEPTION SAVE, DISPATCH, AND RESTORE PATH
// ==============================================================================

.balign 128
aa64_exception_common:
    stp x2,  x3,  [sp, #16]
    stp x4,  x5,  [sp, #32]
    stp x6,  x7,  [sp, #48]
    stp x8,  x9,  [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    stp x18, x19, [sp, #144]
    stp x20, x21, [sp, #160]
    stp x22, x23, [sp, #176]
    stp x24, x25, [sp, #192]
    stp x26, x27, [sp, #208]
    stp x28, x29, [sp, #224]

    // Save SP_EL0 for lower-EL traps (vector_id >= 8), or pre-exception SP_EL1
    // (sp + 304) for current-EL traps (vector_id < 8).
    cmp x0, #8
    b.lo 1f
    mrs x1, sp_el0
    b   2f
1:
    add x1, sp, #304
2:
    stp x30, x1, [sp, #240]

    // Capture return PC (ELR_EL1) and saved processor state (SPSR_EL1).
    mrs x2, elr_el1
    mrs x3, spsr_el1
    stp x2, x3, [sp, #256]

    // Capture syndrome (ESR_EL1) and faulting address (FAR_EL1).
    mrs x4, esr_el1
    mrs x5, far_el1
    stp x4, x5, [sp, #272]

    // Store vector_id (from X0) and zero-fill alignment padding.
    stp x0, xzr, [sp, #288]

    // Pass &frame (current SP) in X0 and enter C handler.
    mov x0, sp
    bl  aa64_exception_dispatch

    // Mask DAIF before restoring ELR_EL1, SPSR_EL1, and SP_EL0 so a late IRQ
    // cannot overwrite them prior to 'eret'.
    msr daifset, #0xf

    // Restore SP_EL0 when returning to EL0 (vector_id >= 8).
    ldr x0, [sp, #288]
    cmp x0, #8
    b.lo 3f
    ldr x1, [sp, #248]
    msr sp_el0, x1
3:
    ldp x2, x3, [sp, #256]
    msr elr_el1, x2
    msr spsr_el1, x3

    ldr x30, [sp, #240]
    ldp x28, x29, [sp, #224]
    ldp x26, x27, [sp, #208]
    ldp x24, x25, [sp, #192]
    ldp x22, x23, [sp, #176]
    ldp x20, x21, [sp, #160]
    ldp x18, x19, [sp, #144]
    ldp x16, x17, [sp, #128]
    ldp x14, x15, [sp, #112]
    ldp x12, x13, [sp, #96]
    ldp x10, x11, [sp, #80]
    ldp x8,  x9,  [sp, #64]
    ldp x6,  x7,  [sp, #48]
    ldp x4,  x5,  [sp, #32]
    ldp x2,  x3,  [sp, #16]
    ldp x0,  x1,  [sp, #0]
    add sp, sp, #304
    eret


// ==============================================================================
// 3. GUARDED KERNEL STACK PIVOT
// ==============================================================================
// Signature: void arch_switch_stack_and_call(UINT64 new_sp, void (*entry)(void*), void* arg)

.global arch_switch_stack_and_call
arch_switch_stack_and_call:
    mov sp, x0
    mov x0, x2
    mov x29, xzr
    mov x30, xzr
    blr x1
1:
    msr daifset, #0xf
    wfi
    b 1b


// ==============================================================================
// 4. EL0 ENTRY TRAMPOLINE
// ==============================================================================
// Signature: void arch_enter_user_mode(UINT64 entry, UINT64 user_sp, UINT64 kstack_top)
// AAPCS64: X0 = entry, X1 = user_sp, X2 = kstack_top.

.global arch_enter_user_mode
arch_enter_user_mode:
    msr daifset, #0xf
    // Anchor SP_EL1 to the top of this task's kernel stack (16-byte aligned).
    bic x2, x2, #15
    mov sp, x2
    msr sp_el0, x1
    msr elr_el1, x0
    msr spsr_el1, xzr       // EL0t (M=0b0000), DAIF=0 (IRQs enabled in EL0)
    isb

    // Wipe all GPRs so no kernel addresses leak into EL0.
    mov x0,  xzr
    mov x1,  xzr
    mov x2,  xzr
    mov x3,  xzr
    mov x4,  xzr
    mov x5,  xzr
    mov x6,  xzr
    mov x7,  xzr
    mov x8,  xzr
    mov x9,  xzr
    mov x10, xzr
    mov x11, xzr
    mov x12, xzr
    mov x13, xzr
    mov x14, xzr
    mov x15, xzr
    mov x16, xzr
    mov x17, xzr
    mov x18, xzr
    mov x19, xzr
    mov x20, xzr
    mov x21, xzr
    mov x22, xzr
    mov x23, xzr
    mov x24, xzr
    mov x25, xzr
    mov x26, xzr
    mov x27, xzr
    mov x28, xzr
    mov x29, xzr
    mov x30, xzr
    eret