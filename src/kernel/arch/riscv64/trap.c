// File: ./src/kernel/arch/riscv64/trap.c
// ==============================================================================
// jOS RISC-V 64 Trap Handling Implementation
// Target:      RISC-V 64 (S-mode Kernel)
// Description: Installs the supervisor trap vector register (stvec) in Direct
//              mode and provides human-readable decoding of RISC-V synchronous
//              exception codes, fault CSRs, and integer registers on panic.
// ==============================================================================

#include <arch/riscv64/trap.h>
#include <arch/irq.h>
#include <lib/kprintf.h>
#include <lib/klog.h>
#include <lib/panic.h>
#include <sched/task.h>
#include <syscall/syscall.h>


// ==============================================================================
// 0. TRAP ENTRY SYMBOL AND EXCEPTION CODE TABLE
// ==============================================================================

// Assembly trap entry point implemented in trap.S.
extern void riscv64_trap_entry(void);

// Translates standard RISC-V privileged specification synchronous exception
// cause codes (scause with bit 63 == 0) into readable descriptions.
static const char* exc_code_name(UINT64 code) {
    switch (code) {
        case 0:  return "Instruction Address Misaligned";
        case 1:  return "Instruction Access Fault";
        case 2:  return "Illegal Instruction";
        case 3:  return "Breakpoint";
        case 4:  return "Load Address Misaligned";
        case 5:  return "Load Access Fault";
        case 6:  return "Store/AMO Address Misaligned";
        case 7:  return "Store/AMO Access Fault";
        case 8:  return "Environment Call from U-mode";
        case 9:  return "Environment Call from S-mode";
        case 12: return "Instruction Page Fault";
        case 13: return "Load Page Fault";
        case 15: return "Store/AMO Page Fault";
        default: return "Unknown Exception";
    }
}


// ==============================================================================
// 1. TRAP VECTOR INSTALLATION
// ==============================================================================

// Disables supervisor interrupts, clears sscratch (reserved for future U-mode
// kernel-stack swapping), and writes riscv64_trap_entry into stvec.
// Clearing bits [1:0] (& ~3ULL) enforces 4-byte alignment and selects Direct
// mode (0b00), meaning every trap jumps to the single entry address.
void riscv64_trap_init(void) {
    UINT64 stvec = ((UINT64)(unsigned long)riscv64_trap_entry) & ~3ULL;
    __asm__ __volatile__(
        "csrc sstatus, 0x2\n\t"
        "csrw sscratch, zero\n\t"
        "csrw stvec, %0"
        :
        : "r"(stvec)
        : "memory"
    );
}


// ==============================================================================
// 2. TRAP REPORTING AND DIAGNOSTIC DUMP
// ==============================================================================

// Prints decoded trap cause, key supervisor CSRs, and all 32 integer registers
// (x00..x31) inside a panic banner, then halts the hart permanently.
void riscv64_trap_dispatch(RiscvTrapFrame* f) {
    // Split scause: MSB (bit 63) differentiates asynchronous Interrupts (1)
    // from synchronous Exceptions (0); bits [62:0] carry the cause code.
    UINT64 is_irq = (f->scause >> 63) & 1ULL;
    UINT64 code   = f->scause & 0x7FFFFFFFFFFFFFFFULL;

    // Route Supervisor Timer (5) and Supervisor External / PLIC (9) interrupts
    // to the portable IRQ dispatcher and return cleanly via 'sret'.
    if (is_irq && (code == 5ULL || code == 9ULL)) {
        irq_dispatch((UINT32)code);
        sched_preempt_if_needed();
        if ((f->sstatus & (1ULL << 8)) == 0ULL) task_check_interrupt();
        return;
    }

    // Check sstatus.SPP (bit 8): 0 means the trap originated from U-mode.
    if ((f->sstatus & (1ULL << 8)) == 0ULL) {
        // Environment call from U-mode (scause == 8): a7=num, a0..a5=args, ret=a0.
        if (f->scause == 8ULL) {
            f->sepc += 4ULL;
            long ret = syscall_dispatch_from_user(f->regs[17],
                                                  f->regs[10], f->regs[11], f->regs[12],
                                                  f->regs[13], f->regs[14], f->regs[15]);
            f->regs[10] = (UINT64)ret;
            return;
        }

        Task* cur = task_current();
        const char* tname = cur ? cur->name : "user";
        UINT32 tid = cur ? cur->id : 0U;
        klog_warn("trap", "[USER FAULT] riscv64 pid=%u name='%s' scause=%llu "
                "sepc=0x%016llx stval=0x%016llx -> killed\n",
                tid, tname,
                (unsigned long long)f->scause,
                (unsigned long long)f->sepc,
                (unsigned long long)f->stval);
        task_exit_code(-1);
    }

    panic_begin("CPU TRAP (RISC-V 64)");


    kprintf("scause : 0x%016llx (%s, code=%llu: %s)\n",
            (unsigned long long)f->scause,
            is_irq ? "Interrupt" : "Exception",
            (unsigned long long)code,
            is_irq ? "Unexpected IRQ" : exc_code_name(code));
    kprintf("sepc   : 0x%016llx\n", (unsigned long long)f->sepc);
    kprintf("stval  : 0x%016llx\n", (unsigned long long)f->stval);
    kprintf("sstatus: 0x%016llx\n\n", (unsigned long long)f->sstatus);

    // Dump all 32 integer registers in two-column pairs for compact output.
    for (int i = 0; i < 32; i += 2) {
        kprintf("x%02d=%016llx  x%02d=%016llx\n",
                i,     (unsigned long long)f->regs[i],
                i + 1, (unsigned long long)f->regs[i + 1]);
    }

    panic_end();
}
