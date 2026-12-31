// File: ./src/kernel/arch/x86_64/idt.c
// ==============================================================================
// jOS x86_64 Interrupt Descriptor Table (IDT) Implementation
// Target:      x86_64 (Ring 0 Long-Mode Kernel)
// Description: Configures the 256-entry 64-bit IDT, wires CPU exception vectors
//              0..31 to assembly stubs in isr.S, and provides human-readable
//              decoding of exception names, Page Fault (#PF) error flags, CR2,
//              CR3, and all general-purpose registers on panic.
// ==============================================================================

#include <arch/x86_64/idt.h>
#include <arch/x86_64/gdt.h>
#include <arch/irq.h>
#include <arch/user_abi.h>
#include <lib/kprintf.h>
#include <lib/klog.h>
#include <lib/panic.h>
#include <sched/task.h>
#include <syscall/syscall.h>


// ==============================================================================
// 0. HARDWARE IDT STRUCTURES & EXCEPTION TABLE
// ==============================================================================

// 16-byte 64-bit IDT gate descriptor splitting a 64-bit ISR handler address
// across three non-contiguous fields (low, mid, high).
typedef struct __attribute__((packed)) {
    UINT16 offset_low;  // Handler bits [15:0]
    UINT16 selector;    // Code segment selector (GDT_KERNEL_CODE = 0x08)
    UINT8  ist;         // Bits [2:0]: IST slot (1..7), or 0 to keep current stack
    UINT8  type_attr;   // P | DPL(2) | 0 | GateType(4) -> 0x8E = 64-bit Interrupt Gate
    UINT16 offset_mid;  // Handler bits [31:16]
    UINT32 offset_high; // Handler bits [63:32]
    UINT32 reserved;    // Must be 0
} IdtEntry;

// 10-byte descriptor operand consumed by the LIDT instruction (limit = size - 1).
typedef struct __attribute__((packed)) {
    UINT16 limit;
    UINT64 base;
} Idtr;

// Table of 48 assembly stub addresses exported from isr.S (.rodata):
//   0..31  : CPU architectural exceptions
//   32..47 : Remapped 8259 PIC hardware IRQs (IRQ0..IRQ15)
extern const UINT64 isr_stub_table[48];
extern void isr_stub_128(void);

// Architectural maximum of 256 interrupt vectors (0..31 exceptions, 32..255 IRQs).
static IdtEntry g_idt[256] __attribute__((aligned(16)));

// Human-readable names for the 32 Intel/AMD architectural exception vectors.
static const char* const g_exc_names[32] = {
    "Divide Error (#DE)",
    "Debug (#DB)",
    "Non-Maskable Interrupt (NMI)",
    "Breakpoint (#BP)",
    "Overflow (#OF)",
    "Bound Range Exceeded (#BR)",
    "Invalid Opcode (#UD)",
    "Device Not Available (#NM)",
    "Double Fault (#DF)",
    "Coprocessor Segment Overrun",
    "Invalid TSS (#TS)",
    "Segment Not Present (#NP)",
    "Stack-Segment Fault (#SS)",
    "General Protection Fault (#GP)",
    "Page Fault (#PF)",
    "Reserved (15)",
    "x87 FPU Error (#MF)",
    "Alignment Check (#AC)",
    "Machine Check (#MC)",
    "SIMD Floating-Point (#XM)",
    "Virtualization Exception (#VE)",
    "Control Protection (#CP)",
    "Reserved (22)",
    "Reserved (23)",
    "Reserved (24)",
    "Reserved (25)",
    "Reserved (26)",
    "Reserved (27)",
    "Hypervisor Injection (#HV)",
    "VMM Communication (#VC)",
    "Security Exception (#SX)",
    "Reserved (31)"
};


// ==============================================================================
// 1. CONTROL REGISTER HELPERS & GATE ENCODING
// ==============================================================================

// Reads CR2 (holds the faulting linear/virtual address after a Page Fault #PF).
static inline UINT64 read_cr2(void) {
    UINT64 val;
    __asm__ __volatile__("mov %%cr2, %0" : "=r"(val));
    return val;
}

// Reads CR3 (physical base address of the currently active PML4 root page table).
static inline UINT64 read_cr3(void) {
    UINT64 val;
    __asm__ __volatile__("mov %%cr3, %0" : "=r"(val));
    return val;
}

// Encodes one 64-bit IDT gate entry targeting a ring-0 kernel code handler.
static void idt_set_gate(UINT8 vector, UINT64 handler, UINT8 ist, UINT8 type_attr) {
    g_idt[vector].offset_low  = (UINT16)(handler & 0xFFFFULL);
    g_idt[vector].selector    = GDT_KERNEL_CODE;
    g_idt[vector].ist         = ist & 0x7U;
    g_idt[vector].type_attr   = type_attr;
    g_idt[vector].offset_mid  = (UINT16)((handler >> 16) & 0xFFFFULL);
    g_idt[vector].offset_high = (UINT32)((handler >> 32) & 0xFFFFFFFFULL);
    g_idt[vector].reserved    = 0U;
}


// ==============================================================================
// 2. IDT INITIALIZATION
// ==============================================================================

// Zeroes all 256 gates, registers exception stubs 0..31 as 64-bit Interrupt
// Gates (0x8E: Present, DPL 0, automatically clears IF on entry), and loads IDTR.
void idt_init(void) {
    UINT8* bytes = (UINT8*)g_idt;
    for (UINT32 i = 0; i < sizeof(g_idt); i++) {
        bytes[i] = 0;
    }

    for (UINT8 i = 0; i < 48; i++) {
        // Vector 8 (#DF) uses TSS IST1 so stack-overflow faults remain catchable.
        UINT8 ist = (i == 8) ? 1U : 0U;
        idt_set_gate(i, isr_stub_table[i], ist, 0x8EU);
    }

    // Vector 0x80 (128): syscall entry gate callable from Ring 3 (DPL=3, 0xEE).
    idt_set_gate(0x80U, (UINT64)isr_stub_128, 0U, 0xEEU);

    Idtr idtr;
    idtr.limit = (UINT16)(sizeof(g_idt) - 1U);
    idtr.base  = (UINT64)g_idt;

    __asm__ __volatile__("lidt (%0)" : : "r"(&idtr) : "memory");
}


// ==============================================================================
// 3. EXCEPTION REPORTING AND DIAGNOSTIC DUMP
// ==============================================================================

// Prints the exception vector, decoded Page Fault details (when vector == 14),
// CR3, control registers, and all general-purpose registers, then halts forever.
void x86_64_exception_dispatch(InterruptFrame* f) {
    // Software syscall gate (int $0x80): rax=num, rdi/rsi/rdx/r10/r8/r9=args.
    if (f->vector == 0x80ULL || f->vector == 0x100ULL) {
        // Linux i386 int 0x80 is outside the supported 64-bit ABI.
        if (f->vector == 0x100ULL) {
            if (f->rip >= ARCH_USER_LIMIT || f->rsp >= ARCH_USER_LIMIT)
                task_exit_code(139);
            if (task_current()->abi != ABI_LINUX) task_exit_code(126);
        } else if (task_current()->abi == ABI_LINUX) {
            f->rax = (UINT64)-38L;
            return;
        }
        long ret = syscall_dispatch_from_user(f->rax,
                                              f->rdi, f->rsi, f->rdx,
                                              f->r10, f->r8,  f->r9);
        f->rax = (UINT64)ret;
        return;
    }
    
    // Route hardware IRQs (vectors 32..255) to the portable IRQ dispatcher
    // and return cleanly so isr.S restores context and executes 'iretq'.
    if (f->vector >= 32ULL) {
        irq_dispatch((UINT32)f->vector);
        sched_preempt_if_needed();
        if ((f->cs & 3ULL) == 3ULL) task_check_interrupt();
        return;
    }
    
    // Hardware faults originating from Ring 3 kill only the offending user task.
    if ((f->cs & 3ULL) == 3ULL) {
        Task* cur = task_current();
        const char* tname = cur ? cur->name : "user";
        UINT32 tid = cur ? cur->id : 0U;
        UINT64 cr2 = (f->vector == 14ULL) ? read_cr2() : 0ULL;
        klog_warn("trap", "[USER FAULT] x86_64 pid=%u name='%s' vec=%llu (%s) "
                "rip=0x%016llx err=0x%llx cr2=0x%016llx -> killed\n",
                tid, tname,
                (unsigned long long)f->vector,
                (f->vector < 32ULL) ? g_exc_names[f->vector] : "Unknown",
                (unsigned long long)f->rip,
                (unsigned long long)f->error_code,
                (unsigned long long)cr2);
        task_exit_code(-1);
    }

    panic_begin("CPU EXCEPTION (x86_64)");

    const char* name = (f->vector < 32) ? g_exc_names[f->vector] : "Unknown Vector";
    kprintf("Vector : %llu - %s\n", (unsigned long long)f->vector, name);
    kprintf("ErrCode: 0x%016llx\n", (unsigned long long)f->error_code);

    // Decode Page Fault (#PF) error code bits:
    //   bit 0 (P)   : 1 = protection violation, 0 = non-present page
    //   bit 1 (W/R) : 1 = write, 0 = read
    //   bit 2 (U/S) : 1 = user mode, 0 = kernel mode
    //   bit 3 (RSVD): 1 = reserved bit set in a page-table entry
    //   bit 4 (I/D) : 1 = caused by an instruction fetch (NX violation)
    if (f->vector == 14) {
        UINT64 ec = f->error_code;
        kprintf("CR2    : 0x%016llx [%s, %s, %s%s%s]\n",
                (unsigned long long)read_cr2(),
                (ec & (1ULL << 0)) ? "Protection" : "NotPresent",
                (ec & (1ULL << 1)) ? "Write"      : "Read",
                (ec & (1ULL << 2)) ? "User"       : "Kernel",
                (ec & (1ULL << 3)) ? ", RSVD"     : "",
                (ec & (1ULL << 4)) ? ", InstFetch": "");
    }

    kprintf("CR3    : 0x%016llx\n\n", (unsigned long long)read_cr3());
    kprintf("RIP=%016llx CS =%04llx RFLAGS=%016llx\n",
            (unsigned long long)f->rip,
            (unsigned long long)f->cs,
            (unsigned long long)f->rflags);
    kprintf("RSP=%016llx SS =%04llx RBP   =%016llx\n\n",
            (unsigned long long)f->rsp,
            (unsigned long long)f->ss,
            (unsigned long long)f->rbp);
    kprintf("RAX=%016llx RBX=%016llx\n", (unsigned long long)f->rax, (unsigned long long)f->rbx);
    kprintf("RCX=%016llx RDX=%016llx\n", (unsigned long long)f->rcx, (unsigned long long)f->rdx);
    kprintf("RSI=%016llx RDI=%016llx\n", (unsigned long long)f->rsi, (unsigned long long)f->rdi);
    kprintf("R8 =%016llx R9 =%016llx\n", (unsigned long long)f->r8,  (unsigned long long)f->r9);
    kprintf("R10=%016llx R11=%016llx\n", (unsigned long long)f->r10, (unsigned long long)f->r11);
    kprintf("R12=%016llx R13=%016llx\n", (unsigned long long)f->r12, (unsigned long long)f->r13);
    kprintf("R14=%016llx R15=%016llx\n", (unsigned long long)f->r14, (unsigned long long)f->r15);

    panic_end();
}
