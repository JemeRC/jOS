// File: ./src/kernel/arch/x86_64/gdt.h
// ==============================================================================
// jOS x86_64 Global Descriptor Table (GDT) Header
// Target:      x86_64 (Ring 0 Long-Mode Kernel)
// Description: Declares the byte-offset segment selectors stored in the kernel
//              GDT and the initialization routine that loads both GDTR and TR
//              (Task Register), plus TSS.rsp0 updating for Ring 3 transitions.
// ==============================================================================

#ifndef X86_64_GDT_H
#define X86_64_GDT_H

#include <bootinfo.h>


// ==============================================================================
// 0. GDT SEGMENT SELECTORS (INDEX * 8 BYTES)
// ==============================================================================
// Entry 0 (0x00) is the mandatory null descriptor. User Data (0x18) is placed
// before User Code (0x20) to match the layout expected by the SYSRET instruction
// once user mode is added (ring-3 code ORs RPL=3 onto these -> 0x1B / 0x23).

#define GDT_KERNEL_CODE 0x08U // Entry 1: 64-bit kernel code segment (DPL 0)
#define GDT_KERNEL_DATA 0x10U // Entry 2: kernel data/stack segment (DPL 0)
#define GDT_USER_DATA   0x18U // Entry 3: user data/stack segment (DPL 3)
#define GDT_USER_CODE   0x20U // Entry 4: 64-bit user code segment (DPL 3)
#define GDT_TSS         0x28U // Entries 5..6: 16-byte 64-bit TSS descriptor


// ==============================================================================
// 1. INITIALIZATION & TSS HELPERS
// ==============================================================================

// Populates the GDT and TSS (with a dedicated IST1 Double Fault stack), executes
// LGDT, reloads CS/DS/ES/FS/GS/SS, and activates the Task Register via LTR.
void gdt_init(void);

// Updates TSS.rsp0 (kernel stack loaded automatically on Ring 3 -> Ring 0).
void gdt_set_rsp0(UINT64 rsp0);

#endif