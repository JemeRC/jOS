// File: ./src/kernel/arch/aarch64/exceptions.c
// ==============================================================================
// jOS AArch64 Exception Handling Implementation
// Target:      AArch64 (EL1 Kernel)
// Description: Loads the EL1 vector base address register (VBAR_EL1) and
//              provides human-readable decoding of AArch64 exception vectors,
//              syndrome classes (EC), and data/instruction abort details.
// ==============================================================================

#include <arch/aarch64/exceptions.h>
#include <arch/aarch64/gicv2.h>
#include <lib/kprintf.h>
#include <lib/klog.h>
#include <lib/panic.h>
#include <sched/task.h>
#include <syscall/syscall.h>


// ==============================================================================
// 0. VECTOR TABLE SYMBOL AND DECODING TABLES
// ==============================================================================

// Base address of the 2 KiB-aligned vector table defined in vectors.S.
extern char aa64_vectors[];

// ARMv8-A divides the 16 vector slots into 4 groups of 4 (Sync, IRQ, FIQ, SError):
//   - Slots  0..3 : Exception from current EL (EL1) using SP_EL0 ("EL1t").
//   - Slots  4..7 : Exception from current EL (EL1) using SP_EL1 ("EL1h").
//   - Slots  8..11: Exception from lower EL (EL0) running 64-bit AArch64.
//   - Slots 12..15: Exception from lower EL (EL0) running 32-bit AArch32.
static const char* const g_vec_names[16] = {
    "Sync (EL1t / SP0)",    "IRQ (EL1t / SP0)",    "FIQ (EL1t / SP0)",    "SError (EL1t / SP0)",
    "Sync (EL1h / SPx)",    "IRQ (EL1h / SPx)",    "FIQ (EL1h / SPx)",    "SError (EL1h / SPx)",
    "Sync (Lower AArch64)", "IRQ (Lower AArch64)", "FIQ (Lower AArch64)", "SError (Lower AArch64)",
    "Sync (Lower AArch32)", "IRQ (Lower AArch32)", "FIQ (Lower AArch32)", "SError (Lower AArch32)"
};

// Translates common Exception Class (EC = ESR_EL1[31:26]) codes into labels.
static const char* esr_ec_name(UINT64 ec) {
    switch (ec) {
        case 0x00: return "Unknown Reason";
        case 0x07: return "Trapped SVE/SIMD/FP";
        case 0x15: return "SVC (AArch64)";
        case 0x20: return "Instruction Abort (Lower EL)";
        case 0x21: return "Instruction Abort (Same EL)";
        case 0x22: return "PC Alignment Fault";
        case 0x24: return "Data Abort (Lower EL)";
        case 0x25: return "Data Abort (Same EL)";
        case 0x26: return "SP Alignment Fault";
        case 0x2C: return "Trapped Floating-Point";
        case 0x2F: return "SError Interrupt";
        case 0x3C: return "BRK Instruction";
        default:   return "Other";
    }
}


// ==============================================================================
// 1. VECTOR TABLE INSTALLATION
// ==============================================================================

// Masks interrupts, points VBAR_EL1 at aa64_vectors, and issues an ISB
// (Instruction Synchronization Barrier) so subsequent instructions immediately
// observe the new vector table base address.
void aa64_exceptions_init(void) {
    UINT64 vbar = (UINT64)(unsigned long)aa64_vectors;
    __asm__ __volatile__(
        "msr daifset, #0xf\n\t"
        "msr vbar_el1, %0\n\t"
        "isb"
        :
        : "r"(vbar)
        : "memory"
    );
}


// ==============================================================================
// 2. FAULT REPORTING AND DIAGNOSTIC DUMP
// ==============================================================================

// Prints decoded syndrome fields and all general-purpose registers for a caught
// exception, then halts the processor permanently.
void aa64_exception_dispatch(Aa64ExceptionFrame* f) {
    // Route hardware IRQs from EL1h (slot 5) and EL1t (slot 1) to GICv2 and
    // return cleanly so vectors.S restores context and executes 'eret'.
    if (f->vector_id == 5ULL || f->vector_id == 1ULL || f->vector_id == 9ULL) {
        if (!gicv2_is_initialized()) {
            panic_begin("UNEXPECTED IRQ BEFORE GIC INIT (AArch64)");
            kprintf("Vector  : %llu\nELR_EL1 : 0x%016llx\nSPSR_EL1: 0x%016llx\n",
                    (unsigned long long)f->vector_id,
                    (unsigned long long)f->elr_el1,
                    (unsigned long long)f->spsr_el1);
            panic_end();
        }
        gicv2_handle_irq();
        sched_preempt_if_needed();
        if (f->vector_id == 9ULL) task_check_interrupt();
        return;
    }

    UINT64 ec = (f->esr_el1 >> 26) & 0x3FULL;

    // AArch64 SVC #0 from EL0 (vector 8, EC=0x15): x8=num, x0..x5=args, ret=x0.
    // Hardware advances ELR_EL1 past SVC automatically, so do not add 4.
    if (f->vector_id == 8ULL && ec == 0x15ULL) {
        long ret = syscall_dispatch_from_user(f->x[8],
                                              f->x[0], f->x[1], f->x[2],
                                              f->x[3], f->x[4], f->x[5]);
        f->x[0] = (UINT64)ret;
        return;
    }

    // Any other lower-EL exception terminates only the offending user task.
    if (f->vector_id >= 8ULL) {
        Task* cur = task_current();
        const char* tname = cur ? cur->name : "user";
        UINT32 tid = cur ? cur->id : 0U;
        klog_warn("trap", "[USER FAULT] aarch64 pid=%u name='%s' vec=%llu ec=0x%02llx (%s) "
                "elr=0x%016llx far=0x%016llx -> killed\n",
                tid, tname,
                (unsigned long long)f->vector_id,
                (unsigned long long)ec,
                esr_ec_name(ec),
                (unsigned long long)f->elr_el1,
                (unsigned long long)f->far_el1);
        task_exit_code(-1);
    }

    panic_begin("CPU EXCEPTION (AArch64)");

    const char* vname = (f->vector_id < 16) ? g_vec_names[f->vector_id] : "Unknown Vector";

    // Extract Exception Class (bits 31..26) and Instruction Specific Syndrome
    // (bits 24..0) from ESR_EL1. Bit 25 (IL) encodes instruction length.
    UINT64 iss = f->esr_el1 & 0x1FFFFFFULL;

    kprintf("Vector  : %llu - %s\n", (unsigned long long)f->vector_id, vname);
    kprintf("ESR_EL1 : 0x%016llx (EC=0x%02llx: %s, ISS=0x%07llx)\n",
            (unsigned long long)f->esr_el1,
            (unsigned long long)ec,
            esr_ec_name(ec),
            (unsigned long long)iss);

    // For Data Aborts (0x24/0x25), bit 6 (WnR = Write not Read) distinguishes
    // read vs. write faults, and bits 5..0 give DFSC (e.g. translation/perm fault).
    if (ec == 0x24 || ec == 0x25) {
        kprintf("DataAbt : %s, DFSC=0x%02llx\n",
                (iss & (1ULL << 6)) ? "Write" : "Read",
                (unsigned long long)(iss & 0x3FULL));
    // For Instruction Aborts (0x20/0x21), bits 5..0 give IFSC.
    } else if (ec == 0x20 || ec == 0x21) {
        kprintf("InstAbt : IFSC=0x%02llx\n", (unsigned long long)(iss & 0x3FULL));
    }

    // Print faulting PC (ELR_EL1), faulting address (FAR_EL1), saved PSTATE, and stack/LR.
    kprintf("ELR_EL1 : 0x%016llx\n", (unsigned long long)f->elr_el1);
    kprintf("FAR_EL1 : 0x%016llx\n", (unsigned long long)f->far_el1);
    kprintf("SPSR_EL1: 0x%016llx\n", (unsigned long long)f->spsr_el1);
    kprintf("SP      : 0x%016llx  LR (X30)=0x%016llx\n\n",
            (unsigned long long)f->sp, (unsigned long long)f->lr);

    // Dump X0..X29 in two-column pairs for compact readability on 80+ col consoles.
    for (int i = 0; i < 30; i += 2) {
        kprintf("X%02d=%016llx  X%02d=%016llx\n",
                i,     (unsigned long long)f->x[i],
                i + 1, (unsigned long long)f->x[i + 1]);
    }

    panic_end();
}
