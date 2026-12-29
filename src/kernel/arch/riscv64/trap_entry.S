// File: ./src/kernel/arch/riscv64/trap.S
// ==============================================================================
// jOS RISC-V 64 Trap Entry Stub, Stack Pivot & U-Mode Trampoline
// Target:      RISC-V 64 (S-mode Kernel)
// Description: Saves/restores the 288-byte RiscvTrapFrame with safe sscratch
//              stack swapping for U-mode traps (invariant: sscratch == 0 in
//              S-mode, sscratch == kstack_top in U-mode), and implements
//              arch_switch_stack_and_call() / arch_enter_user_mode().
// ==============================================================================

.section .text


// ==============================================================================
// 0. S-MODE / U-MODE TRAP ENTRY (stvec TARGET, DIRECT MODE)
// ==============================================================================

.balign 16
.global riscv64_trap_entry
riscv64_trap_entry:
    // Swap sp <-> sscratch atomically:
    //   - From U-mode: sscratch holds kstack_top (> 0), so sp becomes
    //     kstack_top and sscratch holds user_sp.
    //   - From S-mode: sscratch is 0, so swap back and keep sscratch == 0.
    csrrw sp, sscratch, sp
    bnez  sp, .Lfrom_u
    csrrw sp, sscratch, sp
.Lfrom_u:
    addi sp, sp, -288

    sd zero,   0(sp)
    sd ra,     8(sp)
    sd gp,    24(sp)
    sd tp,    32(sp)
    sd t0,    40(sp)
    sd t1,    48(sp)
    sd t2,    56(sp)
    sd s0,    64(sp)
    sd s1,    72(sp)
    sd a0,    80(sp)
    sd a1,    88(sp)
    sd a2,    96(sp)
    sd a3,   104(sp)
    sd a4,   112(sp)
    sd a5,   120(sp)
    sd a6,   128(sp)
    sd a7,   136(sp)
    sd s2,   144(sp)
    sd s3,   152(sp)
    sd s4,   160(sp)
    sd s5,   168(sp)
    sd s6,   176(sp)
    sd s7,   184(sp)
    sd s8,   192(sp)
    sd s9,   200(sp)
    sd s10,  208(sp)
    sd s11,  216(sp)
    sd t3,   224(sp)
    sd t4,   232(sp)
    sd t5,   240(sp)
    sd t6,   248(sp)

    // Determine original SP using sstatus.SPP (bit 8) so even user_sp == 0 is
    // saved accurately without leaking kstack_top. Always leave sscratch == 0
    // while executing inside S-mode.
    csrr t0, sstatus
    andi t0, t0, 0x100
    bnez t0, .Lfrom_s_sp
    csrrw t0, sscratch, zero
    j    .Lsave_sp
.Lfrom_s_sp:
    addi t0, sp, 288
.Lsave_sp:
    sd   t0, 16(sp)

    csrr t0, sepc
    sd   t0, 256(sp)
    csrr t1, sstatus
    sd   t1, 264(sp)
    csrr t2, scause
    sd   t2, 272(sp)
    csrr t3, stval
    sd   t3, 280(sp)

    mv   a0, sp
    call riscv64_trap_dispatch


// ==============================================================================
// 1. TRAP RESTORE AND RETURN PATH
// ==============================================================================

    // Keep sstatus.SIE clear while restoring CSRs and re-arming sscratch;
    // 'sret' will atomically restore SIE <- SPIE.
    csrc sstatus, 0x2

    ld   t0, 256(sp)
    csrw sepc, t0
    ld   t1, 264(sp)
    andi t2, t1, -3
    csrw sstatus, t2

    andi t2, t1, 0x100
    bnez t2, .Lret_s

    // Returning to U-mode (SPP == 0): arm sscratch with kstack_top (sp + 288).
    addi t0, sp, 288
    csrw sscratch, t0

    ld ra,     8(sp)
    ld gp,    24(sp)
    ld tp,    32(sp)
    ld t0,    40(sp)
    ld t1,    48(sp)
    ld t2,    56(sp)
    ld s0,    64(sp)
    ld s1,    72(sp)
    ld a0,    80(sp)
    ld a1,    88(sp)
    ld a2,    96(sp)
    ld a3,   104(sp)
    ld a4,   112(sp)
    ld a5,   120(sp)
    ld a6,   128(sp)
    ld a7,   136(sp)
    ld s2,   144(sp)
    ld s3,   152(sp)
    ld s4,   160(sp)
    ld s5,   168(sp)
    ld s6,   176(sp)
    ld s7,   184(sp)
    ld s8,   192(sp)
    ld s9,   200(sp)
    ld s10,  208(sp)
    ld s11,  216(sp)
    ld t3,   224(sp)
    ld t4,   232(sp)
    ld t5,   240(sp)
    ld t6,   248(sp)
    ld sp,    16(sp)
    sret

.Lret_s:
    // Returning to S-mode (SPP == 1): keep sscratch == 0.
    csrw sscratch, zero

    ld ra,     8(sp)
    ld gp,    24(sp)
    ld tp,    32(sp)
    ld t0,    40(sp)
    ld t1,    48(sp)
    ld t2,    56(sp)
    ld s0,    64(sp)
    ld s1,    72(sp)
    ld a0,    80(sp)
    ld a1,    88(sp)
    ld a2,    96(sp)
    ld a3,   104(sp)
    ld a4,   112(sp)
    ld a5,   120(sp)
    ld a6,   128(sp)
    ld a7,   136(sp)
    ld s2,   144(sp)
    ld s3,   152(sp)
    ld s4,   160(sp)
    ld s5,   168(sp)
    ld s6,   176(sp)
    ld s7,   184(sp)
    ld s8,   192(sp)
    ld s9,   200(sp)
    ld s10,  208(sp)
    ld s11,  216(sp)
    ld t3,   224(sp)
    ld t4,   232(sp)
    ld t5,   240(sp)
    ld t6,   248(sp)
    addi sp, sp, 288
    sret


// ==============================================================================
// 2. GUARDED KERNEL STACK PIVOT
// ==============================================================================
// Signature: void arch_switch_stack_and_call(UINT64 new_sp, void (*entry)(void*), void* arg)

.global arch_switch_stack_and_call
arch_switch_stack_and_call:
    mv sp, a0
    mv a0, a2
    mv s0, zero
    mv ra, zero
    jalr a1
1:
    csrc sstatus, 0x2
    wfi
    j 1b


// ==============================================================================
// 3. U-MODE ENTRY TRAMPOLINE
// ==============================================================================
// Signature: void arch_enter_user_mode(UINT64 entry, UINT64 user_sp, UINT64 kstack_top)
// LP64 ABI: a0 = entry, a1 = user_sp, a2 = kstack_top.

.global arch_enter_user_mode
arch_enter_user_mode:
    csrc sstatus, 0x2

    // Arm sscratch with 16-byte aligned kstack_top for future U-mode traps.
    andi a2, a2, -16
    csrw sscratch, a2
    csrw sepc, a0

    // Clear SPP (bit 8), SIE (bit 1), SPIE (bit 5), and SUM (bit 18) -> 0x40122,
    // then set SPIE=1 so 'sret' enters U-mode with interrupts enabled and SUM=0.
    csrr t0, sstatus
    li   t1, 0x40122
    not  t1, t1
    and  t0, t0, t1
    ori  t0, t0, 0x20
    csrw sstatus, t0

    mv sp, a1
    mv ra, zero
    mv gp, zero
    mv tp, zero
    mv t0, zero
    mv t1, zero
    mv t2, zero
    mv s0, zero
    mv s1, zero
    mv a0, zero
    mv a1, zero
    mv a2, zero
    mv a3, zero
    mv a4, zero
    mv a5, zero
    mv a6, zero
    mv a7, zero
    mv s2, zero
    mv s3, zero
    mv s4, zero
    mv s5, zero
    mv s6, zero
    mv s7, zero
    mv s8, zero
    mv s9, zero
    mv s10, zero
    mv s11, zero
    mv t3, zero
    mv t4, zero
    mv t5, zero
    mv t6, zero
    sret