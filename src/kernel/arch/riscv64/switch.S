// File: ./src/kernel/arch/riscv64/switch.S
// ==============================================================================
// jOS RISC-V 64 Context Switch & Task Stack Init (LP64 ABI)
// ==============================================================================

.section .text

// void arch_context_switch(UINT64* old_sp [a0], UINT64 new_sp [a1])
.balign 16
.global arch_context_switch
arch_context_switch:
    addi sp, sp, -112
    sd ra,   0(sp)
    sd s0,   8(sp)
    sd s1,  16(sp)
    sd s2,  24(sp)
    sd s3,  32(sp)
    sd s4,  40(sp)
    sd s5,  48(sp)
    sd s6,  56(sp)
    sd s7,  64(sp)
    sd s8,  72(sp)
    sd s9,  80(sp)
    sd s10, 88(sp)
    sd s11, 96(sp)

    sd sp, 0(a0)
    mv sp, a1

    ld ra,   0(sp)
    ld s0,   8(sp)
    ld s1,  16(sp)
    ld s2,  24(sp)
    ld s3,  32(sp)
    ld s4,  40(sp)
    ld s5,  48(sp)
    ld s6,  56(sp)
    ld s7,  64(sp)
    ld s8,  72(sp)
    ld s9,  80(sp)
    ld s10, 88(sp)
    ld s11, 96(sp)
    addi sp, sp, 112
    ret

// UINT64 arch_task_stack_init(UINT64 stack_top [a0], void (*trampoline)(void) [a1])
.balign 16
.global arch_task_stack_init
arch_task_stack_init:
    andi a0, a0, -16
    addi a0, a0, -112
    sd a1,     0(a0)   // ra = trampoline
    sd zero,   8(a0)   // s0 (FP) = 0
    sd zero,  16(a0)   // s1
    sd zero,  24(a0)   // s2
    sd zero,  32(a0)   // s3
    sd zero,  40(a0)   // s4
    sd zero,  48(a0)   // s5
    sd zero,  56(a0)   // s6
    sd zero,  64(a0)   // s7
    sd zero,  72(a0)   // s8
    sd zero,  80(a0)   // s9
    sd zero,  88(a0)   // s10
    sd zero,  96(a0)   // s11
    sd zero, 104(a0)   // 16-byte alignment pad
    ret