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

.option push
.option arch, +f

// void arch_fpu_reset(void) — caller must already have sstatus.FS != 0
.balign 16
.global arch_fpu_reset
arch_fpu_reset:
    csrw fcsr, zero
    ret

// RV64F uses the low word of each 8-byte slot. Keep fcsr at offset 256.
.balign 16
.global arch_fpu_save_f
arch_fpu_save_f:
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    fsw f\n, (\n * 8)(a0)
    .endr
    csrr t0, fcsr
    sd t0, 256(a0)
    ret

.balign 16
.global arch_fpu_restore_f
arch_fpu_restore_f:
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    flw f\n, (\n * 8)(a0)
    .endr
    ld t0, 256(a0)
    csrw fcsr, t0
    ret

.option arch, +d
// void arch_fpu_save(ArchFpuState* state [a0]) — 16-byte aligned, 272 B
.balign 16
.global arch_fpu_save
arch_fpu_save:
    fsd f0,   0(a0)
    fsd f1,   8(a0)
    fsd f2,  16(a0)
    fsd f3,  24(a0)
    fsd f4,  32(a0)
    fsd f5,  40(a0)
    fsd f6,  48(a0)
    fsd f7,  56(a0)
    fsd f8,  64(a0)
    fsd f9,  72(a0)
    fsd f10, 80(a0)
    fsd f11, 88(a0)
    fsd f12, 96(a0)
    fsd f13, 104(a0)
    fsd f14, 112(a0)
    fsd f15, 120(a0)
    fsd f16, 128(a0)
    fsd f17, 136(a0)
    fsd f18, 144(a0)
    fsd f19, 152(a0)
    fsd f20, 160(a0)
    fsd f21, 168(a0)
    fsd f22, 176(a0)
    fsd f23, 184(a0)
    fsd f24, 192(a0)
    fsd f25, 200(a0)
    fsd f26, 208(a0)
    fsd f27, 216(a0)
    fsd f28, 224(a0)
    fsd f29, 232(a0)
    fsd f30, 240(a0)
    fsd f31, 248(a0)
    csrr t0, fcsr
    sd t0, 256(a0)
    ret

// void arch_fpu_restore(const ArchFpuState* state [a0]) — 16-byte aligned, 272 B
.balign 16
.global arch_fpu_restore
arch_fpu_restore:
    fld f0,   0(a0)
    fld f1,   8(a0)
    fld f2,  16(a0)
    fld f3,  24(a0)
    fld f4,  32(a0)
    fld f5,  40(a0)
    fld f6,  48(a0)
    fld f7,  56(a0)
    fld f8,  64(a0)
    fld f9,  72(a0)
    fld f10, 80(a0)
    fld f11, 88(a0)
    fld f12, 96(a0)
    fld f13, 104(a0)
    fld f14, 112(a0)
    fld f15, 120(a0)
    fld f16, 128(a0)
    fld f17, 136(a0)
    fld f18, 144(a0)
    fld f19, 152(a0)
    fld f20, 160(a0)
    fld f21, 168(a0)
    fld f22, 176(a0)
    fld f23, 184(a0)
    fld f24, 192(a0)
    fld f25, 200(a0)
    fld f26, 208(a0)
    fld f27, 216(a0)
    fld f28, 224(a0)
    fld f29, 232(a0)
    fld f30, 240(a0)
    fld f31, 248(a0)
    ld t0, 256(a0)
    csrw fcsr, t0
    ret

.option pop
