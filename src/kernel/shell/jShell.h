// File: ./src/kernel/shell/jShell.h
// ==============================================================================
// jOS Interactive Kernel Shell (jShell) Header
// Target:      Architecture-agnostic (Kernel)
// Description: Declares the dedicated kernel shell task reading lines from
//              drivers/input.h and exposing live system diagnostics.
// ==============================================================================

#ifndef SHELL_JSHELL_H
#define SHELL_JSHELL_H

// Spawns the interactive jShell task (returns task ID >= 2, or -1 on error).
int jShell_start(void);

#endif