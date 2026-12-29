// File: ./src/kernel/arch/x86_64/isr.S
// ==============================================================================
// jOS x86_64 Exception Stubs, Syscall Entry, Common ISR & User-Mode Trampoline
// Target:      x86_64 (Ring 0 Long-Mode Kernel, AT&T syntax)
// Description: Defines per-vector assembly entry stubs for CPU exceptions 0..31,
//              PIC IRQs 32..47, and software syscall vector 0x80 (128), saves/
//              restores InterruptFrame matching idt.h, exposes isr_stub_table,
//              and implements arch_switch_stack_and_call() / arch_enter_user_mode().
// ==============================================================================

.section .text


// ==============================================================================
// 0. PER-VECTOR STUB MACROS
// ==============================================================================

.macro ISR_NOERR num
    .balign 8
isr_stub_\num:
    pushq $0
    pushq $\num
    jmp isr_common
.endm

.macro ISR_ERR num
    .balign 8
isr_stub_\num:
    pushq $\num
    jmp isr_common
.endm


// ==============================================================================
// 1. CPU EXCEPTION STUBS (VECTORS 0..31)
// ==============================================================================

ISR_NOERR 0
ISR_NOERR 1
ISR_NOERR 2
ISR_NOERR 3
ISR_NOERR 4
ISR_NOERR 5
ISR_NOERR 6
ISR_NOERR 7
ISR_ERR   8
ISR_NOERR 9
ISR_ERR   10
ISR_ERR   11
ISR_ERR   12
ISR_ERR   13
ISR_ERR   14
ISR_NOERR 15
ISR_NOERR 16
ISR_ERR   17
ISR_NOERR 18
ISR_NOERR 19
ISR_NOERR 20
ISR_ERR   21
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_ERR   29
ISR_ERR   30
ISR_NOERR 31

// ==============================================================================
// 1B. HARDWARE IRQ STUBS (VECTORS 32..47 — REMAPPED 8259 PIC)
// ==============================================================================
ISR_NOERR 32
ISR_NOERR 33
ISR_NOERR 34
ISR_NOERR 35
ISR_NOERR 36
ISR_NOERR 37
ISR_NOERR 38
ISR_NOERR 39
ISR_NOERR 40
ISR_NOERR 41
ISR_NOERR 42
ISR_NOERR 43
ISR_NOERR 44
ISR_NOERR 45
ISR_NOERR 46
ISR_NOERR 47

// ==============================================================================
// 1C. SOFTWARE SYSCALL STUB (VECTOR 0x80 / 128 — DPL 3 INTERRUPT GATE)
// ==============================================================================
.balign 8
.global isr_stub_128
isr_stub_128:
    pushq $0
    pushq $0x80
    jmp isr_common


// ==============================================================================
// 2. COMMON SAVE, C DISPATCH, AND RESTORE PATH
// ==============================================================================

// SYSCALL supplies RCX=return RIP and R11=user flags but leaves RSP
// untouched. FMASK keeps interrupts off until the complete frame exists.
// This scratch slot is consumed before any C call or context switch.
.section .bss
.balign 8
.Luser_sp:
    .quad 0
.section .text
.global x86_syscall_entry
x86_syscall_entry:
    movq %rsp, .Luser_sp(%rip)
    movq x86_syscall_stack(%rip), %rsp
    pushq $0x1b
    pushq .Luser_sp(%rip)
    pushq %r11
    pushq $0x23
    pushq %rcx
    pushq $0
    pushq $0x100       // Internal marker outside the IDT vector range

isr_common:
    pushq %rax
    pushq %rbx
    pushq %rcx
    pushq %rdx
    pushq %rsi
    pushq %rdi
    pushq %rbp
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    // Clear Direction Flag (DF=0) as required by the System V AMD64 ABI.
    cld

    // Pass &InterruptFrame in %rdi, stash exact frame pointer in callee-saved
    // %rbx, and enforce 16-byte stack alignment before calling into C.
    movq %rsp, %rdi
    movq %rsp, %rbx
    andq $-16, %rsp
    call x86_64_exception_dispatch
    movq %rbx, %rsp

    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rbp
    popq %rdi
    popq %rsi
    popq %rdx
    popq %rcx
    popq %rbx
    popq %rax

    // Drop pushed vector + error_code (2 * 8 bytes) before returning via iretq.
    addq $16, %rsp
    iretq


// ==============================================================================
// 3. GUARDED KERNEL STACK PIVOT
// ==============================================================================
// Signature: void arch_switch_stack_and_call(UINT64 new_sp, void (*entry)(void*), void* arg)

.global arch_switch_stack_and_call
arch_switch_stack_and_call:
    movq %rdi, %rsp
    movq %rdx, %rdi
    xorq %rbp, %rbp
    callq *%rsi
1:
    cli
    hlt
    jmp 1b


// ==============================================================================
// 4. RING 3 ENTRY TRAMPOLINE
// ==============================================================================
// Signature: void arch_enter_user_mode(UINT64 entry, UINT64 user_sp, UINT64 kstack_top)
// System V AMD64 ABI: %rdi = entry, %rsi = user_sp, %rdx = kstack_top.

.global arch_enter_user_mode
arch_enter_user_mode:
    cli
    movq %rdi, %r12
    movq %rsi, %r13
    movq %rdx, %rdi
    andq $-16, %rsp
    call gdt_set_rsp0

    // Load Ring 3 data selectors (GDT_USER_DATA 0x18 | RPL 3 = 0x1B).
    movw $0x1B, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs

    // Build iretq frame: SS, RSP, RFLAGS (IF=1, bit 1=1), CS (0x20 | 3), RIP.
    pushq $0x1B
    pushq %r13
    pushq $0x202
    pushq $0x23
    pushq %r12

    // Wipe all GPRs so no kernel addresses leak into Ring 3.
    xorq %rax, %rax
    xorq %rbx, %rbx
    xorq %rcx, %rcx
    xorq %rdx, %rdx
    xorq %rsi, %rsi
    xorq %rdi, %rdi
    xorq %rbp, %rbp
    xorq %r8,  %r8
    xorq %r9,  %r9
    xorq %r10, %r10
    xorq %r11, %r11
    xorq %r12, %r12
    xorq %r13, %r13
    xorq %r14, %r14
    xorq %r15, %r15
    iretq


// ==============================================================================
// 5. ISR STUB ADDRESS TABLE (.rodata)
// ==============================================================================

.section .rodata
.balign 8
.global isr_stub_table
isr_stub_table:
    .quad isr_stub_0
    .quad isr_stub_1
    .quad isr_stub_2
    .quad isr_stub_3
    .quad isr_stub_4
    .quad isr_stub_5
    .quad isr_stub_6
    .quad isr_stub_7
    .quad isr_stub_8
    .quad isr_stub_9
    .quad isr_stub_10
    .quad isr_stub_11
    .quad isr_stub_12
    .quad isr_stub_13
    .quad isr_stub_14
    .quad isr_stub_15
    .quad isr_stub_16
    .quad isr_stub_17
    .quad isr_stub_18
    .quad isr_stub_19
    .quad isr_stub_20
    .quad isr_stub_21
    .quad isr_stub_22
    .quad isr_stub_23
    .quad isr_stub_24
    .quad isr_stub_25
    .quad isr_stub_26
    .quad isr_stub_27
    .quad isr_stub_28
    .quad isr_stub_29
    .quad isr_stub_30
    .quad isr_stub_31
    .quad isr_stub_32
    .quad isr_stub_33
    .quad isr_stub_34
    .quad isr_stub_35
    .quad isr_stub_36
    .quad isr_stub_37
    .quad isr_stub_38
    .quad isr_stub_39
    .quad isr_stub_40
    .quad isr_stub_41
    .quad isr_stub_42
    .quad isr_stub_43
    .quad isr_stub_44
    .quad isr_stub_45
    .quad isr_stub_46
    .quad isr_stub_47

.section .note.GNU-stack,"",@progbits
