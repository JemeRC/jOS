// File: ./src/kernel/arch/x86_64/gdt.c
// ==============================================================================
// jOS x86_64 Global Descriptor Table (GDT) & TSS Implementation
// Target:      x86_64 (Ring 0 Long-Mode Kernel)
// Description: Replaces the bootloader's temporary GDT with a permanent kernel
//              table containing ring-0 and ring-3 flat descriptors plus a 64-bit
//              Task State Segment (TSS). Configures IST1 with a dedicated 16 KiB
//              stack so a Double Fault (#DF) caused by a kernel stack overflow
//              can still run cleanly instead of escalating to a triple fault.
// ==============================================================================

#include <bootinfo.h>
#include <arch/x86_64/gdt.h>


// ==============================================================================
// 0. HARDWARE STRUCTURE DEFINITIONS (PACKED ABI)
// ==============================================================================
// All layouts below follow the Intel/AMD64 Architecture Manual verbatim. The
// 'packed' attribute forbids compiler padding between fields.

// 64-bit Task State Segment (104 bytes). Hardware uses rsp0..rsp2 for ring
// transitions into higher privilege levels and ist1..ist7 (Interrupt Stack Table)
// to force critical faults onto known-good dedicated stacks.
typedef struct __attribute__((packed)) {
    UINT32 reserved0;
    UINT64 rsp0;        // Stack pointer loaded when transitioning ring 3 -> ring 0
    UINT64 rsp1;        // Unused (ring 1)
    UINT64 rsp2;        // Unused (ring 2)
    UINT64 reserved1;
    UINT64 ist1;        // Dedicated stack #1 (wired to Double Fault vector 8)
    UINT64 ist2;
    UINT64 ist3;
    UINT64 ist4;
    UINT64 ist5;
    UINT64 ist6;
    UINT64 ist7;
    UINT64 reserved2;
    UINT16 reserved3;
    UINT16 iopb_offset; // Offset of I/O Permission Bitmap (>= sizeof(Tss64) means none)
} Tss64;

// 16-byte system descriptor pointing to a 64-bit TSS. Unlike 8-byte code/data
// entries, a TSS descriptor spans two GDT slots so it can hold a full 64-bit base.
typedef struct __attribute__((packed)) {
    UINT16 limit_low;   // Limit bits [15:0]
    UINT16 base_low;    // Base bits [15:0]
    UINT8  base_mid;    // Base bits [23:16]
    UINT8  access;      // Access byte (0x89 = Present, DPL 0, 64-bit TSS Available)
    UINT8  gran;        // Flags (bits [7:4]) | Limit bits [19:16] (bits [3:0])
    UINT8  base_high;   // Base bits [31:24]
    UINT32 base_upper;  // Base bits [63:32]
    UINT32 reserved;    // Must be 0
} TssDescriptor64;

// Complete GDT layout: five 8-byte flat segment entries followed by the 16-byte TSS.
typedef struct __attribute__((packed)) {
    UINT64          entries[5];
    TssDescriptor64 tss;
} GdtTable;

// 10-byte pointer operand consumed by the LGDT instruction (limit = size - 1).
typedef struct __attribute__((packed)) {
    UINT16 limit;
    UINT64 base;
} Gdtr;


// ==============================================================================
// 1. STATIC TABLES AND DEDICATED DOUBLE FAULT STACK
// ==============================================================================

static GdtTable g_gdt __attribute__((aligned(16)));
static Tss64    g_tss __attribute__((aligned(16)));

// 16 KiB private stack for IST1 (Double Faults). Stacks grow downward, so
// g_tss.ist1 points to the high end (g_df_stack + sizeof(g_df_stack)).
static UINT8    g_df_stack[16384] __attribute__((aligned(16)));


// ==============================================================================
// 2. GDT AND TSS INITIALIZATION
// ==============================================================================

// Builds the flat 64-bit descriptors, encodes g_tss into slot 5..6, loads GDTR,
// refreshes all segment registers, and loads the Task Register (TR).
void gdt_init(void) {
    // 0: Null, 1: KCode64, 2: KData64, 3: UData64, 4: UCode64
    // In 64-bit long mode, base/limit are ignored for code/data segments; only
    // Present (P), DPL, Type (code/data, writable/readable), and Long (L=bit 53) matter.
    g_gdt.entries[0] = 0x0000000000000000ULL; // Null descriptor (mandatory)
    g_gdt.entries[1] = 0x00209A0000000000ULL; // Access 0x9A (P=1,DPL=0,Code,R), L=1
    g_gdt.entries[2] = 0x0000920000000000ULL; // Access 0x92 (P=1,DPL=0,Data,W)
    g_gdt.entries[3] = 0x0000F20000000000ULL; // Access 0xF2 (P=1,DPL=3,Data,W)
    g_gdt.entries[4] = 0x0020FA0000000000ULL; // Access 0xFA (P=1,DPL=3,Code,R), L=1

    // Zero-initialize the entire TSS before wiring IST1 and disabling IOPB.
    UINT8* tss_bytes = (UINT8*)&g_tss;
    for (UINT32 i = 0; i < sizeof(Tss64); i++) {
        tss_bytes[i] = 0;
    }

    g_tss.ist1        = (UINT64)(g_df_stack + sizeof(g_df_stack));
    g_tss.iopb_offset = (UINT16)sizeof(Tss64);

    // Split the 64-bit TSS address and byte limit into the descriptor's bit fields.
    UINT64 base  = (UINT64)&g_tss;
    UINT32 limit = (UINT32)(sizeof(Tss64) - 1U);

    g_gdt.tss.limit_low  = (UINT16)(limit & 0xFFFFU);
    g_gdt.tss.base_low   = (UINT16)(base & 0xFFFFULL);
    g_gdt.tss.base_mid   = (UINT8)((base >> 16) & 0xFFULL);
    g_gdt.tss.access     = 0x89U; // P=1, DPL=0, S=0 (system), Type=9 (64-bit TSS Available)
    g_gdt.tss.gran       = (UINT8)((limit >> 16) & 0x0FU);
    g_gdt.tss.base_high  = (UINT8)((base >> 24) & 0xFFULL);
    g_gdt.tss.base_upper = (UINT32)((base >> 32) & 0xFFFFFFFFULL);
    g_gdt.tss.reserved   = 0U;

    Gdtr gdtr;
    gdtr.limit = (UINT16)(sizeof(GdtTable) - 1U);
    gdtr.base  = (UINT64)&g_gdt;

    // 1. Load the new GDTR pointer.
    // 2. Reload CS via a synthetic far return (lretq) pushing selector 0x08 and
    //    label 1f, because x86_64 forbids direct 'mov' into CS.
    // 3. Reload all data/stack segment registers with GDT_KERNEL_DATA (0x10).
    // 4. Load the Task Register (TR) with GDT_TSS (0x28); hardware marks it Busy.
    __asm__ __volatile__(
        "lgdt (%0)\n\t"
        "pushq $0x08\n\t"
        "leaq 1f(%%rip), %%rax\n\t"
        "pushq %%rax\n\t"
        "lretq\n\t"
        "1:\n\t"
        "movw $0x10, %%ax\n\t"
        "movw %%ax, %%ds\n\t"
        "movw %%ax, %%es\n\t"
        "movw %%ax, %%fs\n\t"
        "movw %%ax, %%gs\n\t"
        "movw %%ax, %%ss\n\t"
        "movw $0x28, %%ax\n\t"
        "ltr %%ax\n\t"
        :
        : "r"(&gdtr)
        : "rax", "memory"
    );
}

// Updates TSS.rsp0 so hardware switches to the active task's kernel stack
// when taking an interrupt, exception, or 'int 0x80' syscall from Ring 3.
// Single CPU. Move the entry stack and scratch slot to per-CPU storage for SMP.
UINT64 x86_syscall_stack;
void gdt_set_rsp0(UINT64 rsp0) {
    x86_syscall_stack = rsp0;
    g_tss.rsp0 = rsp0;
}
