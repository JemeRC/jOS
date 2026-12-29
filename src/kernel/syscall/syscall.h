// File: ./src/kernel/syscall/syscall.h
// ==============================================================================
// jOS Portable System Call Dispatcher Header
// Target:      Architecture-agnostic (Kernel)
// Description: Declares initialization and user/kernel entry points invoked by
//              architecture syscall trap handlers (x86_64, AArch64, RISC-V 64).
// ==============================================================================

#ifndef SYSCALL_SYSCALL_H
#define SYSCALL_SYSCALL_H

#include <bootinfo.h>
#include <syscall_abi.h>

// Caches HHDM offset so user-buffer copies can safely walk physical frames.
void syscall_init(UINT64 hhdm_offset);

// Invoked by Ring 3 / EL0 / U-mode trap handlers (strict user-VA validation).
long syscall_dispatch_from_user(UINT64 num,
                                UINT64 a0, UINT64 a1, UINT64 a2,
                                UINT64 a3, UINT64 a4, UINT64 a5);

// Kernel-mode entry point for self-tests and internal callers.
long syscall_dispatch_kernel(UINT64 num,
                             UINT64 a0, UINT64 a1, UINT64 a2,
                             UINT64 a3, UINT64 a4, UINT64 a5);

#endif