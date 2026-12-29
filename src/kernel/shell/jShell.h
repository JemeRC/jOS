// File: ./src/kernel/shell/jShell.h
// ==============================================================================
// jOS Interactive Kernel Shell (jShell) Header
// Target:      Architecture-agnostic (Kernel)
// Description: Declares the fallback kernel shell reading lines from
//              drivers/input.h and exposing live system diagnostics.
// ==============================================================================

#ifndef SHELL_JSHELL_H
#define SHELL_JSHELL_H

// Run on the caller's stack, even if a new task cannot be allocated.
__attribute__((noreturn)) void jShell_run(void);

#endif
